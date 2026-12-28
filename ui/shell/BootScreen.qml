pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: boot
    required property var host
    objectName: "bootScreen"
    color: "#061831"
    focus: true
    readonly property bool compact: height < 500
    function finish(): void { host.booting = false }
    Keys.onEscapePressed: finish()
    MouseArea { anchors.fill: parent; onClicked: boot.finish() }
    Column {
        id: title
        anchors.horizontalCenter: parent.horizontalCenter
        y: boot.compact ? 28 : Math.round(boot.height * 0.16)
        spacing: 10
        Image {
            objectName: "bootFin"
            anchors.horizontalCenter: parent.horizontalCenter
            width: boot.height < 500 ? 74 : 110; height: width * 0.78
            sourceSize: Qt.size(width, height)
            source: "art/fin.svg"
            transform: Translate {
                NumberAnimation on y {
                    running: !boot.host.reduced
                    from: -24; to: 0; duration: 750; easing.type: Easing.OutCubic
                }
            }
        }
        Text {
            text: "ORCA"; color: "white"; font.pixelSize: 27; font.letterSpacing: 5; font.bold: true
            anchors.horizontalCenter: parent.horizontalCenter
        }
        Rectangle {
            width: 138; height: 4; radius: 2; color: "#274362"
            Rectangle {
                width: 46; height: 4; radius: 2; color: "#72f3df"
                objectName: "bootPulse"
                SequentialAnimation on x {
                    running: !boot.host.reduced
                    loops: Animation.Infinite
                    NumberAnimation { from: 0; to: 92; duration: 680; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 92; to: 0; duration: 680; easing.type: Easing.InOutSine }
                }
            }
        }
    }
    Item {
        x: 24; width: parent.width - 48
        height: boot.compact ? 192 : 220
        anchors.bottom: parent.bottom; anchors.bottomMargin: boot.compact ? 12 : 24
        Text {
            text: boot.host.systemInfo.kernel
            color: "#85eee9"; font.pixelSize: 15; font.bold: true
            width: parent.width; textFormat: Text.PlainText; elide: Text.ElideRight
        }
        Text {
            objectName: "bootMessages"
            text: boot.host.systemInfo.bootLog
            y: 30
            width: parent.width; height: parent.height - 64
            maximumLineCount: Math.floor(height / 21)
            lineHeightMode: Text.FixedHeight; lineHeight: 21
            wrapMode: Text.Wrap; textFormat: Text.PlainText; elide: Text.ElideRight
            color: "#d9e6fa"; font.pixelSize: boot.compact ? 13 : 14
        }
        Text {
            objectName: "bootContinue"
            text: "Ketuk untuk lanjut"; color: "#a6bedc"; font.pixelSize: 13
            anchors.bottom: parent.bottom
        }
    }
    Timer { running: true; interval: boot.host.reduced ? 800 : 2600; onTriggered: boot.finish() }
}
