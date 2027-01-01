pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtWayland.Compositor

ColumnLayout {
    id: clients
    required property var host
    required property var compositor
    property bool keyboardOpen: false
    property string inputMessage: ""
    readonly property bool showing: !!compositor && host.page === "Firefox"
        && host.foreground && !host.locked && !host.panel
    spacing: 6
    onShowingChanged: if (!showing) keyboardOpen = false
    Item {
        id: viewport
        objectName: "waylandViewport"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        function resizeClients(): void {
            if (clients.compositor) clients.compositor.viewportSize = Qt.size(Math.round(width), Math.round(height))
        }
        onWidthChanged: resizeClients()
        onHeightChanged: resizeClients()
        Component.onCompleted: resizeClients()
        Repeater {
            model: clients.compositor ? clients.compositor.toplevels : []
            delegate: ShellSurfaceItem {
                id: client
                required property var modelData
                objectName: "waylandClient"
                shellSurface: modelData
                autoCreatePopupItems: true
                focusOnClick: true
                touchEventsEnabled: true
                visible: clients.showing && !clients.compositor.secure
                    && clients.compositor.activeSurface === modelData
                paintEnabled: visible
                inputEventsEnabled: visible && clients.compositor.inputAllowed
                function focusClient(): void {
                    if (visible && clients.compositor.inputAllowed && !clients.keyboardOpen
                        && surface && surface.hasContent) {
                        clients.compositor.activate(client.modelData)
                        client.takeFocus()
                    }
                }
                Component.onCompleted: Qt.callLater(focusClient)
                onVisibleChanged: if (visible) Qt.callLater(focusClient)
                Connections {
                    target: client.surface
                    function onHasContentChanged() { client.focusClient() }
                }
                Connections {
                    target: clients.compositor
                    function onInputChanged() { client.focusClient() }
                }
            }
        }
        Label {
            objectName: "browserStatus"
            anchors.centerIn: parent
            width: parent.width - 24
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: clients.host.muted
            text: clients.host.appServices?.browserMessage || "Menunggu jendela Firefox…"
            visible: !clients.compositor || clients.compositor.toplevels.length === 0
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Button {
            objectName: "browserKeyboard"
            text: clients.keyboardOpen ? "Sembunyikan" : "Papan ketik"
            Layout.minimumHeight: 44
            onClicked: {
                clients.keyboardOpen = !clients.keyboardOpen
                if (clients.keyboardOpen) browserText.forceActiveFocus()
            }
        }
        Item { Layout.fillWidth: true }
        Button {
            objectName: "browserBackspace"
            text: "Hapus"
            Layout.minimumHeight: 44
            onClicked: clients.compositor.sendKey(Qt.Key_Backspace)
        }
        Button {
            objectName: "browserEnter"
            text: "Enter"
            Layout.minimumHeight: 44
            onClicked: clients.compositor.sendKey(Qt.Key_Return)
        }
    }
    TextField {
        id: browserText
        objectName: "browserText"
        Layout.fillWidth: true
        Layout.minimumHeight: 44
        visible: clients.keyboardOpen
        maximumLength: 4096
        placeholderText: clients.inputMessage || "Teks untuk bidang aktif di Firefox"
        Accessible.name: "Teks untuk Firefox"
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
        function commit(): void {
            if (clients.compositor.sendText(text)) { clear(); clients.inputMessage = "" }
            else clients.inputMessage = "Bidang aktif belum menerima teks ini."
            forceActiveFocus()
        }
        onAccepted: commit()
    }
    KeyboardPanel {
        host: clients.host
        field: browserText
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        active: clients.keyboardOpen && clients.showing
        actionText: "Kirim"
        panelHeight: Math.min(244, Math.max(176, clients.host.height * 0.3))
        onDone: browserText.commit()
        onDismissed: clients.keyboardOpen = false
    }
}
