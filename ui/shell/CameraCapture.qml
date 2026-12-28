pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtMultimedia

ColumnLayout {
    id: capture
    objectName: "cameraCapture"
    required property var files
    property bool requested: false
    property string result: ""
    spacing: 10
    MediaDevices { id: devices }
    CaptureSession {
        camera: Camera {
            id: sensor
            cameraDevice: devices.defaultVideoInput
            active: capture.requested && devices.videoInputs.length > 0
            onErrorOccurred: (_, description) => { capture.requested = false; capture.result = description }
        }
        imageCapture: ImageCapture {
            id: photo
            onImageSaved: (_, fileName) => capture.result = "Tersimpan di Berkas · " + fileName.split("/").pop()
            onErrorOccurred: (_, code, description) => capture.result = description
        }
        videoOutput: viewfinder
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        color: "#091523"
        clip: true
        VideoOutput { id: viewfinder; anchors.fill: parent; fillMode: VideoOutput.PreserveAspectFit }
        Label {
            anchors.centerIn: parent
            width: parent.width - 24
            visible: !sensor.active
            text: devices.videoInputs.length ? "Kamera tertutup" : "Tidak ada kamera yang dapat dibuka."
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: "white"
        }
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: capture.result
        textFormat: Text.PlainText
        color: palette.windowText
        wrapMode: Text.WordWrap
        maximumLineCount: 3
        elide: Text.ElideMiddle
    }
    RowLayout {
        Layout.fillWidth: true
        Button {
            Layout.minimumHeight: 46
            Layout.fillWidth: true
            text: capture.requested ? "Tutup kamera" : "Buka kamera"
            enabled: devices.videoInputs.length > 0
            onClicked: { capture.result = ""; capture.requested = !capture.requested }
        }
        Button {
            Layout.minimumHeight: 46
            Layout.fillWidth: true
            text: "Ambil foto"
            enabled: sensor.active && photo.readyForCapture && !!capture.files
            onClicked: {
                const destination = capture.files.newPhotoPath()
                if (destination) photo.captureToFile(destination)
                else capture.result = "Folder Berkas tidak bisa ditulisi."
            }
        }
    }
}
