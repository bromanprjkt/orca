pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Flickable {
    id: pinPage
    required property var host
    readonly property var lock: host.screenLock
    readonly property bool submitting: lock.ready && !lock.busy && lock.remaining === 0
    property bool removing: false
    property TextField entry: pin
    objectName: "pinSettings"
    contentWidth: width
    contentHeight: form.implicitHeight + 22
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    onMovingChanged: if (host.frameTiming) host.frameTiming.scrolling(pinPage, moving)
    Component.onCompleted: lock.checkSensor()
    Component.onDestruction: if (lock) lock.cancelFinger()
    function submit(): void {
        if (!submitting || pin.text.length < 6) return
        lock.setup(pin.text, confirmation.text)
        pin.clear()
        confirmation.clear()
    }
    component Copy: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: pinPage.host.ink
        font.pixelSize: pinPage.host.font.pixelSize - 1
    }
    component Secret: TextField {
        id: secret
        Layout.fillWidth: true
        Layout.preferredHeight: 50
        enabled: pinPage.submitting
        echoMode: TextInput.Password
        passwordMaskDelay: 0
        maximumLength: 12
        validator: RegularExpressionValidator { regularExpression: /[0-9]{0,12}/ }
        inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        color: pinPage.host.ink
        placeholderTextColor: pinPage.host.muted
        Accessible.name: placeholderText
        leftPadding: 15
        onActiveFocusChanged: if (activeFocus) pinPage.entry = secret
        background: GlassSurface { host: pinPage.host; light: !pinPage.host.dark; tintStrength: 0.72; radius: 12; border.color: secret.activeFocus ? pinPage.host.accent : "transparent"; border.width: 2 }
    }
    component Action: Button {
        id: action
        Layout.fillWidth: true
        Layout.minimumHeight: 46
        background: GlassSurface { host: pinPage.host; light: !pinPage.host.dark; tintStrength: 0.72; pressed: action.down; radius: 13; border.color: action.visualFocus ? pinPage.host.accent : "transparent"; border.width: 2 }
        contentItem: Label { text: action.text; color: pinPage.host.accent; font.pixelSize: pinPage.host.font.pixelSize - 1; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; wrapMode: Text.WordWrap }
        Keys.onReturnPressed: click()
    }
    ColumnLayout {
        id: form
        width: pinPage.width
        spacing: 10
        GlassSurface {
            host: pinPage.host; light: !pinPage.host.dark; tintStrength: 0.72
            Layout.fillWidth: true
            implicitHeight: identity.implicitHeight + 36
            radius: 14
            ColumnLayout {
                id: identity
                x: 18; y: 18; width: parent.width - 36
                spacing: 12
                UiSymbol { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 36; Layout.preferredHeight: 40; name: "lock"; color: pinPage.host.accent }
                Copy { text: pinPage.lock.configured ? "PIN layar aktif" : "Lindungi layar ORCA"; font.pixelSize: 22; font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter }
                Copy { text: "Gunakan 6–12 digit. PIN diminta setelah boot, penguncian layar dan tiga menit tanpa aktivitas."; color: pinPage.host.muted; font.pixelSize: 14; horizontalAlignment: Text.AlignHCenter }
            }
        }
        Secret {
            id: pin
            objectName: "pinInput"
            visible: pinPage.lock.ready && !pinPage.lock.configured
            placeholderText: "PIN baru"
            onAccepted: confirmation.forceActiveFocus()
        }
        Secret {
            id: confirmation
            objectName: "pinConfirm"
            visible: pin.visible
            placeholderText: "Ulangi PIN baru"
            onAccepted: pinPage.submit()
        }
        GridLayout {
            Layout.fillWidth: true
            visible: pin.visible
            enabled: pinPage.submitting
            columns: 3
            rowSpacing: 6
            columnSpacing: 6
            Repeater {
                model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "Hapus", "0", "Lanjut"]
                Button {
                    id: key
                    required property string modelData
                    objectName: "pin-" + modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 47
                    text: modelData
                    font.pixelSize: modelData.length === 1 ? 23 : 15
                    palette.buttonText: pinPage.host.ink
                    background: GlassSurface { host: pinPage.host; light: !pinPage.host.dark; tintStrength: 0.72; pressed: key.down; radius: 12; border.color: key.visualFocus ? pinPage.host.accent : "transparent"; border.width: 2 }
                    Keys.onReturnPressed: click()
                    onClicked: {
                        const target = pinPage.entry
                        if (modelData === "Lanjut") {
                            if (target === pin && pin.text.length >= 6) confirmation.forceActiveFocus()
                            else pinPage.submit()
                        } else if (modelData === "Hapus") {
                            if (target.selectedText.length) target.remove(target.selectionStart, target.selectionEnd)
                            else if (target.cursorPosition) target.remove(target.cursorPosition - 1, target.cursorPosition)
                        } else if (target.text.length < 12) target.insert(target.cursorPosition, modelData)
                    }
                }
            }
        }
        Action {
            objectName: "pinSubmit"
            enabled: pinPage.lock.ready && (pinPage.lock.configured || pinPage.submitting && pin.text.length >= 6 && confirmation.text.length >= 6)
            opacity: enabled ? 1 : 0.5
            text: pinPage.lock.configured ? "Kunci sekarang" : "Aktifkan PIN"
            onClicked: pinPage.lock.configured ? pinPage.lock.lock() : pinPage.submit()
        }
        Copy {
            objectName: "pinMessage"
            visible: !!text
            text: pinPage.lock.busy ? "Memeriksa PIN…" : pinPage.lock.remaining > 0
                  ? (pinPage.lock.message ? pinPage.lock.message + " " : "") + "Coba lagi dalam " + pinPage.lock.remaining + " dtk."
                  : pinPage.lock.message
            color: pinPage.host.muted
        }
        Copy {
            Layout.topMargin: 12
            text: "Sidik jari"
            font.weight: Font.DemiBold
        }
        Copy {
            text: pinPage.lock.biometricMessage || (pinPage.lock.sensorBusy ? "Memeriksa sensor…" : "Sensor sidik jari belum tersedia.")
            color: pinPage.host.muted
            font.pixelSize: 14
        }
        Copy {
            visible: pinPage.lock.sensor && !pinPage.lock.canManage
            text: pinPage.lock.configured ? "Kunci dan buka kembali dengan PIN untuk mengelola sidik jari." : "Buat PIN sebelum mendaftarkan sidik jari."
            color: pinPage.host.muted
            font.pixelSize: 14
        }
        Action {
            visible: pinPage.lock.sensor && (pinPage.lock.canManage || pinPage.lock.sensorBusy)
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
