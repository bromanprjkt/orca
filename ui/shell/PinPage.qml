pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: pinPage
    onMovingChanged: if (pinPage.host.frameTiming) pinPage.host.frameTiming.scrolling(pinPage, moving)
    required property var host
    property bool unlocking: false
    signal cancel()
    readonly property var lock: host.screenLock
    readonly property color ink: unlocking ? "white" : host.ink
    readonly property color secondary: unlocking ? "#d4e7fa" : host.muted
    readonly property color surface: unlocking ? "#e51a3a5d" : host.surface
    readonly property bool submitting: lock.ready && !lock.busy && lock.remaining === 0
    objectName: unlocking ? "lockPad" : "pinSettings"
    contentWidth: width
    contentHeight: form.y + form.implicitHeight + 20
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    Component.onCompleted: {
        if (unlocking && lock.ready) pin.forceActiveFocus()
        if (!unlocking) lock.checkSensor()
    }
    Component.onDestruction: if (lock && (!unlocking || lock.locked)) lock.cancelFinger()
    property bool removing: false
    function submit(): void {
        if (!submitting || pin.text.length < 6) return
        if (unlocking) lock.unlock(pin.text)
        else lock.setup(pin.text, confirmation.text)
        pin.clear()
        confirmation.clear()
    }
    component Secret: TextField {
        Layout.fillWidth: true
        Layout.minimumHeight: 46
        echoMode: TextInput.Password
        inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        validator: RegularExpressionValidator { regularExpression: /[0-9]{0,12}/ }
        maximumLength: 12
        color: pinPage.ink
        placeholderTextColor: pinPage.secondary
        horizontalAlignment: pinPage.unlocking ? TextInput.AlignHCenter : TextInput.AlignLeft
        passwordMaskDelay: 0
        Accessible.name: placeholderText
        background: Rectangle { color: pinPage.surface; radius: 14; border.color: pinPage.unlocking ? "#81dccd" : pinPage.host.accent }
    }
    component Copy: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: pinPage.ink
    }
    ColumnLayout {
        id: form
        x: pinPage.unlocking ? Math.max(pinPage.host.gutter, (pinPage.width - 340) / 2) : 0
        y: pinPage.unlocking ? Math.max(12, (pinPage.height - implicitHeight) * 0.44) : 0
        width: pinPage.width - x * 2
        spacing: pinPage.unlocking ? 12 : 8
        Copy {
            text: pinPage.unlocking ? "Masukkan PIN" : pinPage.lock.configured ? "PIN aktif" : "Buat PIN layar"
            font.pixelSize: pinPage.host.font.pixelSize + 2
            font.weight: Font.DemiBold
            horizontalAlignment: pinPage.unlocking ? Text.AlignHCenter : Text.AlignLeft
        }
        Copy {
            visible: !pinPage.unlocking
            text: "Gunakan 6–12 digit. PIN melindungi layar ORCA dan akan diminta setelah tiga menit tanpa aktivitas atau saat ORCA dibuka kembali."
            color: pinPage.host.muted
        }
        Secret {
            id: pin
            objectName: "pinInput"
            visible: pinPage.lock.ready && (pinPage.unlocking ? pinPage.lock.configured : !pinPage.lock.configured)
            enabled: pinPage.submitting
            placeholderText: pinPage.unlocking ? "Masukkan PIN" : "PIN baru"
            onAccepted: pinPage.unlocking ? pinPage.submit() : confirmation.forceActiveFocus()
        }
        Secret {
            id: confirmation
            objectName: "pinConfirm"
            visible: pin.visible && !pinPage.unlocking
            enabled: pin.enabled
            placeholderText: "Ulangi PIN baru"
            onAccepted: pinPage.submit()
        }
        GridLayout {
            columns: 3
            rowSpacing: pinPage.unlocking ? 8 : 5
            columnSpacing: rowSpacing
            Layout.fillWidth: true
            visible: pin.visible
            enabled: pinPage.submitting
            Repeater {
                model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "Hapus", "0", "Lanjut"]
                Button {
                    id: digit
                    objectName: "pin-" + modelData
                    required property string modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: pinPage.unlocking && pinPage.height >= 600 ? 53 : 44
                    focusPolicy: Qt.NoFocus
                    text: modelData
                    font.pixelSize: pinPage.unlocking && modelData.length === 1 ? 23 : pinPage.host.font.pixelSize
                    palette.buttonText: pinPage.ink
                    background: Rectangle {
                        anchors.centerIn: parent
                        width: pinPage.unlocking && digit.modelData.length === 1 ? height : parent.width
                        height: parent.height
                        radius: pinPage.unlocking ? height / 2 : 12
                        color: digit.down ? (pinPage.unlocking ? "#7288a4" : pinPage.host.pressed)
                               : pinPage.unlocking ? (digit.modelData.length === 1 ? "#34ffffff" : "transparent") : pinPage.surface
                    }
                    onClicked: {
                        const target = confirmation.visible && confirmation.activeFocus ? confirmation : pin
                        if (modelData === "Lanjut") {
                            if (confirmation.visible && target === pin && pin.text.length >= 6)
                                confirmation.forceActiveFocus()
                            else pinPage.submit()
                        } else if (modelData === "Hapus") {
                            if (target.selectedText.length) target.remove(target.selectionStart, target.selectionEnd)
                            else if (target.cursorPosition > 0) target.remove(target.cursorPosition - 1, target.cursorPosition)
                        } else {
                            if (target.text.length < 12) target.insert(target.cursorPosition, modelData)
                            target.forceActiveFocus()
                        }
                    }
                }
            }
        }
        Button {
            id: submit
            objectName: "pinSubmit"
            Layout.fillWidth: true
            Layout.preferredHeight: 46
            visible: pin.visible || pinPage.lock.ready
            enabled: visible && (!pinPage.lock.configured && pinPage.unlocking
                     || pinPage.lock.configured && !pinPage.unlocking
                     || pinPage.submitting && pin.text.length >= 6
                        && (pinPage.unlocking || confirmation.text.length >= 6))
            text: pinPage.unlocking ? (pinPage.lock.configured ? "Buka" : "Buka layar")
                  : pinPage.lock.configured ? "Kunci sekarang" : "Aktifkan PIN"
            palette.buttonText: enabled ? (pinPage.unlocking ? "#082540" : "white") : pinPage.secondary
            background: Rectangle {
                radius: 12
                color: !submit.enabled ? pinPage.surface : pinPage.unlocking ? (submit.down ? "#56c4b7" : "#80f2df")
                     : submit.down ? "#08507e" : "#086297"
                border.width: submit.visualFocus ? 2 : 0
                border.color: pinPage.host.accent
            }
            onClicked: {
                if (pinPage.unlocking && !pinPage.lock.configured) pinPage.lock.dismiss()
                else if (pinPage.lock.configured && !pinPage.unlocking) pinPage.lock.lock()
                else pinPage.submit()
            }
            Keys.onReturnPressed: click()
        }
        Copy {
            objectName: "pinMessage"
            visible: text.length > 0
            text: pinPage.lock.busy ? "Memeriksa PIN…" : pinPage.lock.remaining > 0
                  ? (pinPage.lock.message ? pinPage.lock.message + " " : "") + "Coba lagi dalam " + pinPage.lock.remaining + " dtk."
                  : pinPage.lock.message
            color: pinPage.secondary
            horizontalAlignment: pinPage.unlocking ? Text.AlignHCenter : Text.AlignLeft
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            Layout.minimumHeight: 44
            visible: pinPage.unlocking && pinPage.lock.ready
            enabled: !pinPage.lock.busy
            onClicked: pinPage.cancel()
            flat: true
            text: "Batal"
            contentItem: Label {
                text: "Batal"; color: "white"
                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            }
        }
        Button {
            Layout.fillWidth: true; Layout.minimumHeight: 46
            visible: pinPage.unlocking && pinPage.lock.biometricUnlock
            text: pinPage.lock.sensorBusy ? "Batalkan pemindaian" : "Gunakan sidik jari"
            onClicked: pinPage.lock.sensorBusy ? pinPage.lock.cancelFinger() : pinPage.lock.scanFinger()
        }
        Copy {
            visible: !pinPage.unlocking || !!pinPage.lock.biometricMessage && pinPage.lock.enrolled
            text: pinPage.lock.biometricMessage || (pinPage.lock.sensorBusy ? "Memeriksa sensor…" : "Sensor sidik jari belum tersedia.")
            color: pinPage.secondary
        }
        Copy {
            visible: !pinPage.unlocking && pinPage.lock.sensor && !pinPage.lock.canManage
            text: pinPage.lock.configured ? "Kunci dan buka kembali dengan PIN untuk mengelola sidik jari." : "Buat PIN sebelum mendaftarkan sidik jari."
            color: pinPage.host.muted
        }
        Button {
            Layout.fillWidth: true; Layout.minimumHeight: 46
            visible: !pinPage.unlocking && pinPage.lock.sensor && (pinPage.lock.canManage || pinPage.lock.sensorBusy)
            text: pinPage.lock.sensorBusy ? "Batal" : !pinPage.lock.enrolled ? "Daftarkan telunjuk kanan"
                  : pinPage.removing ? "Konfirmasi hapus semua sidik jari" : "Hapus sidik jari"
            onClicked: {
                if (pinPage.lock.sensorBusy) pinPage.lock.cancelFinger()
                else if (!pinPage.lock.enrolled) pinPage.lock.registerFinger()
                else if (!pinPage.removing) pinPage.removing = true
                else { pinPage.removing = false; pinPage.lock.removeFingers() }
            }
        }
    }
}
