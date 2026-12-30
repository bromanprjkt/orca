pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

FocusScope {
    id: screen
    required property var host
    readonly property var lock: host.screenLock
    property bool entering: !lock.ready
    readonly property bool compact: height < 540
    objectName: "lockScreen"
    focus: true
    function reveal(): void {
        if (!lock.ready || lock.screenOff) return
        if (lock.configured) entering = true
        else lock.dismiss()
    }
    Keys.onEscapePressed: if (lock.ready && !lock.busy) entering = false
    Rectangle { anchors.fill: parent; color: "#092348" }
    Image {
        anchors.fill: parent
        source: "art/tide.svg"
        sourceSize: Qt.size(390, 760)
        fillMode: Image.PreserveAspectCrop
        visible: !screen.host.memory.low
    }
    Rectangle {
        anchors.fill: parent
        visible: !screen.entering
        gradient: Gradient {
            GradientStop { position: 0; color: "#55001536" }
            GradientStop { position: 0.51; color: "#00001536" }
            GradientStop { position: 0.72; color: "#13001536" }
            GradientStop { position: 1; color: "#db011531" }
        }
    }
    Rectangle {
        anchors.fill: parent
        color: screen.host.opaque ? "#0a2548" : "#e509203f"
        visible: screen.entering
    }
    StatusStrip { host: screen.host; width: screen.width; secure: true }
    Item {
        anchors.fill: parent
        visible: !screen.entering
        Column {
            id: header
            y: Math.max(52, Math.round(screen.height * 0.112))
            width: parent.width
            spacing: screen.compact ? 3 : 7
            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 24; height: 24
                source: "art/lock.svg"
            }
            Label {
                objectName: "lockDate"
                anchors.horizontalCenter: parent.horizontalCenter
                text: screen.host.today
                font.pixelSize: screen.compact ? 16 : 20
                font.weight: Font.Medium
                color: "#f2f8ff"
            }
            Label {
                objectName: "lockTime"
                width: parent.width - 30
                anchors.horizontalCenter: parent.horizontalCenter
                topPadding: -Math.round(font.pixelSize * 0.15)
                bottomPadding: topPadding
                text: screen.host.clock
                font.pixelSize: Math.round(Math.min(screen.height * 0.194, screen.width * 0.315))
                font.letterSpacing: -3
                font.weight: Font.DemiBold
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 36
                maximumLineCount: 1
                horizontalAlignment: Text.AlignHCenter
                color: "white"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: screen.host.battery.charging && screen.host.battery.percent >= 0
                text: "Mengisi daya · " + screen.host.battery.percent + "%"
                font.pixelSize: 15; font.weight: Font.DemiBold
                color: "white"
            }
        }
        Button {
            id: open
            objectName: "unlockAction"
            anchors.bottom: parent.bottom
            anchors.bottomMargin: screen.compact ? 10 : 23
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 24; height: 65
            focus: visible
            text: screen.lock.configured ? "Usap ke atas untuk memasukkan PIN" : "Usap ke atas untuk membuka"
            Accessible.name: screen.lock.configured ? "Masukkan PIN" : "Buka layar"
            background: Rectangle { color: "transparent"; radius: 16; border.color: open.visualFocus ? "white" : "transparent" }
            contentItem: Label {
                text: open.text; color: "white"; font.weight: Font.Medium; font.pixelSize: 15
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
            }
            onClicked: screen.reveal()
            Keys.onReturnPressed: click()
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 10
            width: Math.min(134, parent.width * 0.36); height: 5; radius: 3; color: "white"
        }
        MouseArea {
            anchors.fill: parent
            property point start
            onPressed: mouse => start = Qt.point(mouse.x, mouse.y)
            onReleased: mouse => {
                const dy = start.y - mouse.y
                const dx = Math.abs(start.x - mouse.x)
                if (dy > 48 && dy > dx || (Math.hypot(dx, dy) < 9 && start.y >= open.y)) screen.reveal()
            }
        }
    }
    Loader {
        anchors.fill: parent
        anchors.topMargin: 46
        active: screen.entering
        focus: active
        sourceComponent: PinPage { host: screen.host; unlocking: true; onCancel: screen.entering = false }
    }
}
