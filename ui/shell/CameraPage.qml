pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: page
    required property var host
    readonly property bool active: host.foreground && host.page === "Kamera" && !host.locked && !host.panel
    spacing: 10
    objectName: "cameraPage"
    Loader {
        id: camera
        Layout.fillWidth: true
        Layout.fillHeight: true
        active: page.active && !!page.host.appServices?.cameraAvailable
        Component.onCompleted: setSource("CameraCapture.qml", { files: page.host.inventory })
    }
    Label {
        Layout.fillWidth: true
        visible: !camera.active || camera.status === Loader.Error
        text: "Kamera belum tersedia. Periksa paket multimedia dan dukungan kamera perangkat."
        color: page.host.ink
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
    }
}
