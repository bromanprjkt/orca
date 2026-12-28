pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

FocusScope {
    id: home
    required property var host
    readonly property bool compact: height < 540
    readonly property int dockWidth: Math.min(width - 28, host.apps.length * 92 + 20)
    readonly property int iconSize: Math.min(compact ? 51 : 64, (dockWidth - 24) / host.apps.length - 11)

    Column {
        width: parent.width
        y: home.compact ? 58 : Math.round(parent.height * 0.136)
        spacing: home.compact ? -3 : -8
        Label {
            width: parent.width
            text: Qt.locale("id_ID").toString(home.host.now, "dddd, d MMMM")
            color: "#e4faff"
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: home.compact ? 17 : 20
            font.weight: Font.Medium
        }
        Label {
            width: parent.width - 24
            anchors.horizontalCenter: parent.horizontalCenter
            text: home.host.clock
            color: "white"
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Math.min(home.height * 0.158, home.width * 0.276)
            font.letterSpacing: home.compact ? -2 : -4
            font.weight: Font.DemiBold
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 36
            maximumLineCount: 1
        }
    }
    Button {
        id: recent
        objectName: "recentApps"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: dock.top
        anchors.bottomMargin: home.compact ? 1 : 13
        height: 46
        width: 112
        text: "Terbaru"
        Accessible.name: "Aplikasi terbaru"
        background: Rectangle {
            anchors.centerIn: parent
            width: parent.width
            height: 34
            radius: 17
            border.color: recent.visualFocus ? "white" : "#54ffffff"
            color: home.host.opaque ? "#0b2852" : recent.down ? "#ef093459" : "#a70a284c"
        }
        contentItem: Row {
            spacing: 7
            leftPadding: 9
            Item {
                width: 18
                height: 16
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    width: 12
                    height: 12
                    radius: 3
                    border.width: 1.5
                    border.color: "#dcf7ff"
                    color: "transparent"
                }
                Rectangle {
                    x: 5
                    y: 4
                    width: 12
                    height: 12
                    radius: 3
                    border.width: 1.5
                    border.color: "white"
                    color: "#284468"
                }
            }
            Label {
                text: recent.text
                color: "white"
                font.pixelSize: 14
                font.weight: Font.Medium
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Keys.onReturnPressed: click()
        onClicked: home.host.openPanel("recent")
    }
    Rectangle {
        id: dock
        width: home.dockWidth
        height: home.iconSize + (home.compact ? 45 : 55)
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: home.compact ? 35 : 46
        radius: home.compact ? 27 : 36
        border.color: "#76e5fdff"
        gradient: Gradient {
            GradientStop { position: 0; color: home.host.opaque ? "#264976" : "#5568b9e9" }
            GradientStop { position: 1; color: home.host.opaque ? "#152945" : "#49334e7d" }
        }
        Row {
            anchors.centerIn: parent
            Repeater {
                model: home.host.apps
                Button {
                    id: app
                    required property string modelData
                    required property int index
                    width: (dock.width - 18) / home.host.apps.length
                    height: dock.height - 12
                    padding: 0
                    objectName: modelData
                    text: home.host.shortName(modelData)
                    Accessible.name: modelData
                    focus: index === 0
                    focusPolicy: Qt.StrongFocus
                    Keys.onReturnPressed: click()
                    onClicked: home.host.launch(modelData)
                    background: Rectangle {
                        color: "transparent"
                        radius: 18
                        border.width: app.visualFocus ? 2 : 0
                        border.color: "white"
                    }
                    contentItem: Item {
                        Column {
                            anchors.centerIn: parent
                            spacing: home.compact ? 4 : 7
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: home.iconSize
                                height: width
                                source: home.host.icon(app.modelData)
                                scale: app.down && !home.host.reduced ? 0.9 : 1
                                opacity: app.down ? 0.82 : 1
                                Behavior on scale { NumberAnimation { duration: 100; easing.type: Easing.OutCubic } }
                            }
                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: app.text
                                font.pixelSize: home.compact || home.width < 340 ? 12 : 13
                                font.weight: Font.Medium
                                color: "white"
                            }
                        }
                    }
                }
            }
        }
    }
}
