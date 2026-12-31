pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: inbox
    required property var host
    readonly property bool compact: height < 430
    spacing: compact ? 8 : 15
    ClockFace {
        host: inbox.host
        compact: inbox.compact
        Layout.fillWidth: true
        Layout.preferredHeight: inbox.compact ? 94 : Math.min(185, inbox.height * 0.28)
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 7
        Layout.preferredHeight: 44
        Label {
            text: "Pusat Notifikasi"
            color: "white"
            font.pixelSize: inbox.compact ? 22 : 26
            font.weight: Font.DemiBold
            Layout.fillWidth: true
            minimumPixelSize: 18
            fontSizeMode: Text.HorizontalFit
        }
        Button {
            id: clear
            objectName: "clearNotices"
            visible: list.count > 0
            Layout.preferredWidth: 96
            Layout.preferredHeight: 44
            text: "Bersihkan"
            Accessible.name: "Hapus semua notifikasi"
            font.pixelSize: 14
            palette.buttonText: "white"
            background: GlassSurface { host: inbox.host; anchors.centerIn: parent; width: parent.width; height: 38; radius: 19; pressed: clear.down; highlighted: clear.visualFocus }
            onClicked: inbox.host.notices.clear()
            Keys.onReturnPressed: click()
        }
    }
    ListView {
        id: list
        objectName: "noticeList"
        Layout.fillHeight: true
        Layout.fillWidth: true
        clip: true
        spacing: 9
        model: inbox.host.notices
        boundsBehavior: Flickable.StopAtBounds
        displaced: Transition {
            enabled: !inbox.host.reduced
            NumberAnimation { property: "y"; duration: 260; easing.type: Easing.BezierSpline; easing.bezierCurve: inbox.host.motion.curve }
        }
        remove: Transition {
            enabled: !inbox.host.reduced
            NumberAnimation { property: "opacity"; to: 0; duration: 160 }
        }
        ScrollBar.vertical: ScrollBar {}
        onMovingChanged: if (inbox.host.frameTiming) inbox.host.frameTiming.scrolling(list, moving)
        delegate: GlassSurface {
            id: notice
            host: inbox.host
            required property int index
            required property string origin
            required property string destination
            required property string summary
            required property double created
            width: list.width
            height: Math.max(84, copy.implicitHeight + 25)
            radius: 22
            pressed: open.down
            highlighted: open.visualFocus
            motionOffset: list.contentY + swipe.dx
            ListView.onRemove: enabled = false
            Image {
                id: logo
                x: 12
                y: 17
                width: inbox.width < 300 ? 32 : 37
                height: width
                source: inbox.host.icon(notice.destination) || "art/app-settings.svg"
            }
            Column {
                id: copy
                x: logo.x + logo.width + 10
                y: 12
                width: notice.width - x - 15
                spacing: 4
                RowLayout {
                    width: parent.width
                    Label {
                        Layout.fillWidth: true
                        text: notice.origin
                        color: "white"
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        wrapMode: Text.WordWrap
                    }
                    Label { color: "#d6dfe1"; font.pixelSize: 11; text: inbox.host.timeAt(notice.created) }
                }
                Label {
                    text: notice.summary
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    width: parent.width
                    color: "#f8fafa"
                    font.pixelSize: inbox.host.font.pixelSize - 2
                }
            }
            Button {
                id: open
                objectName: "notice-" + notice.index
                anchors.fill: parent
                flat: true
                background: null
                Accessible.name: notice.origin + ", " + notice.summary + ". Buka " + notice.destination
                onClicked: inbox.host.openNotice(notice.index)
                Keys.onReturnPressed: click()
                MouseArea {
                    id: swipe
                    anchors.fill: parent
                    property point start
                    property real dx: 0
                    Behavior on dx {
                        enabled: !swipe.pressed && !inbox.host.reduced
                        NumberAnimation { duration: 240; easing.type: Easing.BezierSpline; easing.bezierCurve: inbox.host.motion.curve }
                    }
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
                        if (distance > notice.width * 0.35 && distance > Math.abs(end.y - start.y)) inbox.host.notices.remove(notice.index)
                        else if (Math.hypot(distance, end.y - start.y) < 9) open.click()
                    }
                }
            }
            transform: Translate { x: swipe.dx }

        }
        Column {
            objectName: "emptyNotifications"
            visible: !list.count
            width: parent.width - 24
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(12, (parent.height - height) * 0.28)
            spacing: 12
            Label { width: parent.width; text: "Tidak ada notifikasi"; color: "white"; font.pixelSize: 19; font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter }
            Label { width: parent.width; text: "Kabar dari sistem dan aplikasi akan muncul di sini."; color: "#e0e7e8"; font.pixelSize: 14; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap }

        }
    }
    Button {
        id: quiet
        objectName: "inboxQuiet"
        Layout.alignment: Qt.AlignHCenter
        Layout.preferredHeight: 44
        text: inbox.host.quiet ? "Jangan Ganggu aktif" : "Jangan Ganggu"
        leftPadding: 18
        rightPadding: 18
        palette.buttonText: "white"
        font.pixelSize: 14
        Accessible.checkable: true
        Accessible.checked: inbox.host.quiet
        background: GlassSurface { host: inbox.host; radius: 22; pressed: quiet.down; selected: false; tintStrength: inbox.host.quiet ? 0.7 : 0.4; highlighted: quiet.visualFocus }
        onClicked: inbox.host.toggle("quiet")
        Keys.onReturnPressed: click()
    }
}
