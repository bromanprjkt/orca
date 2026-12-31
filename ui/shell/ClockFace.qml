pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Column {
    id: face
    required property var host
    property bool compact: false
    property bool showLock: false
    property string timeName: ""
    property color ink: "#ffffff"
    spacing: compact ? 0 : 3
    Item {
        width: parent.width
        height: visible ? (face.compact ? 29 : 39) : 0
        visible: face.showLock
        UiSymbol { anchors.horizontalCenter: parent.horizontalCenter; name: "lock"; width: 20; height: 23; color: face.ink }
    }
    Label {
        width: parent.width - 24
        anchors.horizontalCenter: parent.horizontalCenter
        text: face.host.today
        font.pixelSize: face.compact ? 16 : 19
        font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignHCenter
        color: face.ink
        wrapMode: Text.WordWrap
    }
    Label {
        objectName: face.timeName
        width: parent.width - 24
        anchors.horizontalCenter: parent.horizontalCenter
        topPadding: -8
        bottomPadding: -8
        text: face.host.clock
        color: face.ink
        font.pixelSize: Math.round(Math.min(face.width * 0.275, face.compact ? 76 : 108))
        font.weight: Font.Bold
        font.letterSpacing: -3
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 35
        maximumLineCount: 1
        horizontalAlignment: Text.AlignHCenter
    }
}
