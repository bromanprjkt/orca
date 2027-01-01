pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtWayland.Compositor

Item {
    id: clients
    required property var host
    required property var compositor
    readonly property bool showing: !!compositor && host.page === "Firefox"
        && host.foreground && !host.locked && !host.panel
    Item {
        id: viewport
        objectName: "waylandViewport"
        width: parent.width
        height: parent.height - keyboard.implicitHeight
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
                // Keep desktop clients with a larger minimum width completely visible.
                scale: Math.min(viewport.width / Math.max(1, width), viewport.height / Math.max(1, height))
                transformOrigin: Item.TopLeft
                x: Math.round((viewport.width - width * scale) / 2)
                y: Math.round((viewport.height - height * scale) / 2)
                visible: clients.showing && !clients.compositor.secure
                    && clients.compositor.activeSurface === modelData
                paintEnabled: visible
                inputEventsEnabled: visible && clients.compositor.inputAllowed
                onMouseRelease: clients.compositor.updateKeyboard()
                function focusClient(): void {
                    if (visible && clients.compositor.inputAllowed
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
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(320, parent.width - 44)
            spacing: 20
            visible: !clients.compositor || clients.compositor.toplevels.length === 0
            Label {
                objectName: "browserStatus"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: clients.host.muted
                text: clients.host.appServices?.browserMessage || "Membuka Firefox…"
            }
            Button {
                objectName: "browserRetry"
                Layout.alignment: Qt.AlignHCenter
                Layout.minimumHeight: 44
                text: "Coba lagi"
                visible: !!clients.host.appServices && !clients.host.appServices.browserRunning
                onClicked: clients.host.appServices.openBrowser()
            }
        }
    }
    KeyboardPanel {
        id: keyboard
        host: clients.host
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: clients.showing && clients.compositor.keyboardRequested
        inputEnabled: active
        actionText: "Enter"
        panelHeight: Math.min(244, Math.max(220, clients.host.height * 0.3))
        onTextEntered: text => clients.compositor.sendText(text)
        onBackspace: clients.compositor.sendKey(Qt.Key_Backspace)
        onDone: clients.compositor.sendKey(Qt.Key_Return)
        onDismissed: clients.compositor.dismissKeyboard()
    }
}
