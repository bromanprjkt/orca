pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

FocusScope {
    id: sheet
    required property var host
    readonly property bool recent: host.shownPanel === "recent"
    readonly property bool notices: host.shownPanel === "notifications"
    readonly property bool compact: height < 535
    Wallpaper { anchors.fill: parent; soft: !sheet.notices; opacity: sheet.host.cover }
    Rectangle {
        anchors.fill: parent
        color: sheet.notices ? "#66081016" : sheet.host.opaque ? "#ec243235" : "#7020292d"
        opacity: sheet.host.cover
        MouseArea { anchors.fill: parent; onClicked: sheet.host.closePanel() }
    }
    ColumnLayout {
        id: tray
        anchors.horizontalCenter: parent.horizontalCenter
        width: sheet.recent ? parent.width : Math.min(460, parent.width - (sheet.notices ? 24 : 40))
        height: parent.height - (sheet.compact ? 91 : 108)
        spacing: sheet.compact ? 7 : 13
        y: Math.round((sheet.compact ? 48 : 58) + (sheet.recent ? 92 : sheet.notices ? -72 : -120) * (1 - sheet.host.cover) - sheet.host.lift * 0.4)
        scale: sheet.host.spatialMotion ? 0.96 + sheet.host.cover * 0.04 : 1
        opacity: sheet.host.cover
        RowLayout {
            visible: !sheet.notices && !sheet.recent
            Layout.fillWidth: true
            Layout.leftMargin: sheet.recent ? 20 : 0
            Layout.rightMargin: sheet.recent ? 20 : 0
            Layout.preferredHeight: 44
            Label {
                Layout.fillWidth: true
                text: sheet.recent ? "Aplikasi terbaru" : sheet.notices ? "" : "Pusat Kontrol"
                color: "white"
                font.weight: Font.Bold
                font.pixelSize: sheet.compact ? 24 : 28
                minimumPixelSize: 19
                fontSizeMode: Text.HorizontalFit
            }

        }
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            sourceComponent: sheet.recent ? recentPage : sheet.notices ? noticesPage : controls
        }
    }
    Component { id: controls; ControlCenter { host: sheet.host } }
    Component { id: noticesPage; Notifications { host: sheet.host } }
    Component { id: recentPage; RecentApps { host: sheet.host } }
}
