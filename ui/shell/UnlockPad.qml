pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

FocusScope {
    id: pad
    required property var host
    readonly property var lock: host.screenLock
    readonly property bool compact: height < 560
    readonly property bool submitting: lock.ready && !lock.busy && lock.remaining === 0
    readonly property int keySize: Math.max(44, Math.min(80, Math.floor((height - 190) / 4)))
    signal cancel()
    objectName: "lockPad"
    Component.onCompleted: if (lock.ready) pin.forceActiveFocus()
    Component.onDestruction: if (lock && lock.locked) lock.cancelFinger()
    function submit(): void {
        if (!submitting || pin.text.length < 6) return
        lock.unlock(pin.text)
        pin.clear()
    }
    Keys.onEscapePressed: if (!lock.busy) pad.cancel()
    TextField {
        id: pin
        objectName: "pinInput"
        width: 1
        height: 1
        opacity: 0
        echoMode: TextInput.Password
        passwordMaskDelay: 0
        maximumLength: 12
        enabled: pad.submitting
        validator: RegularExpressionValidator { regularExpression: /[0-9]{0,12}/ }
        inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
        onAccepted: pad.submit()
        Accessible.name: "PIN layar"
    }
    UiSymbol {
        name: "lock"
        anchors.horizontalCenter: parent.horizontalCenter
        y: pad.compact ? 4 : 9
        width: 20
        height: 24
    }
    Flickable {
        anchors.fill: parent
        anchors.topMargin: pad.compact ? 30 : Math.min(105, pad.height * 0.13)
        anchors.bottomMargin: 20
        contentWidth: width
        contentHeight: form.implicitHeight + 14
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ColumnLayout {
            id: form
            x: Math.max(16, (pad.width - 300) / 2)
            width: pad.width - x * 2
            spacing: pad.compact ? 4 : 17
            Label {
                text: "Masukkan PIN"
                color: "white"
                font.pixelSize: pad.compact ? 21 : 23
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
            }
            Row {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: pad.compact ? 0 : 4
                Layout.bottomMargin: pad.compact ? 0 : 13
                spacing: pin.text.length > 8 ? 12 : 18
                Repeater {
                    model: Math.max(6, pin.text.length)
                    Rectangle {
                        required property int index
                        width: 10
                        height: 10
                        radius: 5
                        color: index < pin.text.length ? "white" : "transparent"
                        border.color: "white"
                        border.width: 1.5
                        scale: index < pin.text.length && !pad.host.reduced ? 1.12 : 1
                        Behavior on scale { enabled: !pad.host.reduced; NumberAnimation { duration: 180; easing.type: Easing.OutBack; easing.overshoot: 0.5 } }
                    }
                }
            }
            Label {
                objectName: "pinMessage"
                visible: !!text
                Layout.fillWidth: true
                text: pad.lock.busy ? "Memeriksa PIN…" : pad.lock.remaining > 0
                      ? (pad.lock.message ? pad.lock.message + " " : "") + "Coba lagi dalam " + pad.lock.remaining + " dtk."
                      : pad.lock.message
                color: "#ffffff"
                font.pixelSize: 14
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
            GridLayout {
                Layout.fillWidth: true
                Layout.topMargin: pad.compact ? 0 : 19
                columns: 3
                rowSpacing: pad.compact ? 4 : 13
                columnSpacing: pad.compact ? 8 : 16
                enabled: pad.submitting
                Repeater {
                    model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "Batal", "0", "Hapus"]
                    Button {
                        id: digit
                        required property string modelData
                        objectName: "pin-" + modelData
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: pad.keySize
                        padding: 0
                        Accessible.name: modelData
                        background: GlassSurface {
                            host: pad.host
                            anchors.centerIn: parent
                            width: pad.keySize
                            height: width
                            radius: width / 2
                            visible: digit.modelData.length === 1 || digit.visualFocus || digit.down
                            pressed: digit.down
                            highlighted: digit.visualFocus
                            tintStrength: 0.35
                        }
                        contentItem: Column {
                            topPadding: pad.keySize < 55 ? 1 : 8
                            Label {
                                width: parent.width
                                text: digit.modelData === "Hapus" ? "⌫" : digit.modelData
                                font.pixelSize: digit.modelData.length === 1 ? pad.keySize < 55 ? 25 : 35 : 14
                                font.weight: Font.Normal
                                color: "white"
                                horizontalAlignment: Text.AlignHCenter
                                height: digit.modelData.length === 1 && pad.keySize >= 55 ? pad.keySize * 0.55 : pad.keySize - 2
                                verticalAlignment: Text.AlignVCenter
                            }
                            Label {
                                visible: pad.keySize >= 55 && !!text
                                text: ({"2": "ABC", "3": "DEF", "4": "GHI", "5": "JKL", "6": "MNO", "7": "PQRS", "8": "TUV", "9": "WXYZ"})[digit.modelData] || ""
                                width: parent.width
                                color: "white"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                                font.letterSpacing: 2
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }
                        Keys.onReturnPressed: click()
                        onClicked: {
                            if (modelData === "Batal") pad.cancel()
                            else if (modelData === "Hapus") pin.remove(Math.max(0, pin.text.length - 1), pin.text.length)
                            else if (pin.text.length < 12) pin.insert(pin.text.length, modelData)
                        }
                    }
                }
            }
            Button {
                id: submit
                objectName: "pinSubmit"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 160
                Layout.preferredHeight: 44
                text: "Buka"
                enabled: pad.submitting && pin.text.length >= 6
                opacity: enabled ? 1 : 0.6
                background: GlassSurface {
                    host: pad.host
                    radius: 22
                    pressed: submit.down
                    highlighted: submit.visualFocus
                }
                contentItem: Label { text: submit.text; color: "white"; font.pixelSize: 17; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                onClicked: pad.submit()
                Keys.onReturnPressed: click()
            }
            Button {
                Layout.fillWidth: true
                Layout.minimumHeight: 44
                visible: pad.lock.biometricUnlock
                text: pad.lock.sensorBusy ? "Batalkan pemindaian" : "Gunakan sidik jari"
                palette.buttonText: "white"
                flat: true
                onClicked: pad.lock.sensorBusy ? pad.lock.cancelFinger() : pad.lock.scanFinger()
            }
            Label {
                visible: pad.lock.enrolled && !!pad.lock.biometricMessage
                Layout.fillWidth: true
                text: pad.lock.biometricMessage
                textFormat: Text.PlainText
                color: "white"
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }
}
