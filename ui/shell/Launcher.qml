pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

FocusScope {
    id: home
    required property var host
    readonly property bool compact: height < 540
    readonly property int columns: width < 340 ? 3 : 4
    readonly property int iconSize: Math.min(compact ? 54 : 68, Math.floor((width - 32) / columns) - 15)
    readonly property var pinned: ["Berkas", "Firefox", "Pengaturan", "Kamera"].filter(name => host.apps.includes(name))
    property bool searching: false
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var results: host.apps.filter(name => (name + " " + host.shortName(name)).toLowerCase().includes(query))
    onVisibleChanged: if (!visible) { searching = false; search.clear() }
    Keys.onEscapePressed: event => {
        if (searching) { searching = false; search.clear(); event.accepted = true }
        else event.accepted = false
    }
    component App: Button {
        id: app
        required property string name
        property bool docked: false
        objectName: docked ? "dock-" + name : name
        text: home.host.shortName(name)
        Accessible.name: name
        padding: 0
        focusPolicy: Qt.StrongFocus
        width: docked ? dock.width / home.pinned.length : grid.width / home.columns
        height: docked ? dock.height : home.iconSize + (home.compact ? 25 : 33)
        onClicked: home.host.launch(name, false, artwork, true)
        Keys.onReturnPressed: click()
        background: Rectangle {
            anchors.centerIn: parent
            width: home.iconSize + 8
            height: app.docked ? width : parent.height
            radius: 18
            color: "transparent"
            border.width: app.visualFocus ? 2 : 0
            border.color: "white"
        }
        contentItem: Item {
            Image {
                id: artwork
                anchors.horizontalCenter: parent.horizontalCenter
                y: app.docked ? (parent.height - height) / 2 : 2
                width: home.iconSize
                height: width
                sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                source: home.host.icon(app.name)
                scale: app.down && !home.host.reduced ? 0.91 : 1
                opacity: app.down ? 0.8 : 1
                Behavior on scale {
                    enabled: !home.host.reduced
                    NumberAnimation { duration: app.down ? 100 : 260; easing.type: Easing.OutBack; easing.overshoot: 0.45 }
                }
            }
            Label {
                visible: !app.docked
                anchors.top: artwork.bottom
                anchors.topMargin: 5
                anchors.horizontalCenter: parent.horizontalCenter
                text: app.text
                width: parent.width - 5
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                font.pixelSize: home.host.largeText ? 14 : 12
                font.weight: Font.Medium
                color: "white"
                style: Text.Outline
                styleColor: "#66202b30"
            }
        }
    }
    TextField {
        id: search
        objectName: "appSearch"
        visible: home.searching
        x: 20
        y: home.compact ? 54 : 62
        width: home.width - 40
        height: 46
        leftPadding: 42
        rightPadding: 44
        color: "white"
        font.pixelSize: 17
        placeholderText: "Cari aplikasi"
        placeholderTextColor: "#d0d3d4"
        Accessible.name: placeholderText
        maximumLength: 64
        onAccepted: { home.searching = false; search.clear() }
        background: GlassSurface {
            host: home.host
            radius: 13
            highlighted: search.activeFocus
            tintStrength: 0.7
            UiSymbol { name: "search"; x: 13; y: 13; width: 20; height: 20 }
        }
        Button {
            id: closeSearch
            objectName: "closeAppSearch"
            anchors.right: parent.right
            width: 44
            height: 46
            text: "×"
            font.pixelSize: 24
            palette.buttonText: "white"
            Accessible.name: "Tutup pencarian aplikasi"
            background: Rectangle { radius: 12; color: closeSearch.down ? "#5b6367" : "transparent"; border.color: closeSearch.visualFocus ? "white" : "transparent" }
            onClicked: { home.searching = false; search.clear() }
            Keys.onReturnPressed: click()
        }
    }
    Flickable {
        visible: !home.searching
        x: 12
        y: home.searching ? 126 : home.compact ? 66 : 78
        width: home.width - 24
        height: Math.max(0, (home.searching ? keyboard.y - 10 : searchAction.y - 16) - y)
        contentWidth: width
        contentHeight: grid.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Grid {
            id: grid
            columns: home.columns
            width: parent.width
            rowSpacing: home.compact ? 7 : 14
            Repeater {
                model: home.results
                App {
                    required property string modelData
                    required property int index
                    name: modelData
                    focus: index === 0
                }
            }
        }
        Label {
            objectName: "emptyAppSearch"
            visible: !home.results.length
            width: parent.width - 20
            anchors.horizontalCenter: parent.horizontalCenter
            y: 28
            text: "Aplikasi tidak ditemukan. Coba nama lain."
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            color: "white"
            font.pixelSize: 17
        }
    }
    ListView {
        id: searchResults
        objectName: "appResults"
        visible: home.searching
        x: 20; y: home.compact ? 108 : 120
        width: home.width - 40
        height: Math.max(44, keyboard.y - y - 8)
        clip: true
        spacing: 5
        model: home.results
        boundsBehavior: Flickable.StopAtBounds
        delegate: Button {
            id: result
            required property string modelData
            objectName: "search-" + modelData
            width: searchResults.width
            height: home.compact ? 48 : 58
            padding: 7
            Accessible.name: modelData
            background: Rectangle { radius: 13; color: result.down ? "#e0475053" : "#d72a3438"; border.color: result.visualFocus ? "white" : "transparent"; border.width: 2 }
            contentItem: Row {
                spacing: 12
                Image { width: result.height - 14; height: width; source: home.host.icon(result.modelData) }
                Label { text: result.modelData; color: "white"; font.pixelSize: 17; height: parent.height; verticalAlignment: Text.AlignVCenter }
            }
            onClicked: home.host.launch(modelData)
            Keys.onReturnPressed: click()
        }
        Label {
            objectName: "emptyAppSearch"
            visible: !home.results.length
            width: parent.width - 12
            x: 6; y: 5
            text: "Aplikasi tidak ditemukan. Coba nama lain."
            color: "white"
            font.pixelSize: 15
            wrapMode: Text.WordWrap
        }
    }
    Button {
        id: searchAction
        objectName: "homeSearch"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: dock.top
        anchors.bottomMargin: home.compact ? 2 : 13
        width: 96
        height: 44
        visible: !home.searching
        Accessible.name: "Cari aplikasi"
        background: GlassSurface {
            host: home.host
            anchors.centerIn: parent
            width: parent.width
            height: 31
            radius: 16
            pressed: searchAction.down
            highlighted: searchAction.visualFocus
            tintStrength: 0.3
        }
        contentItem: Item {
            Row {
                objectName: "homeSearchContent"
                anchors.centerIn: parent
                spacing: 6
                UiSymbol { name: "search"; width: 15; height: 15; anchors.verticalCenter: parent.verticalCenter }
                Label { text: "Cari"; color: "white"; font.pixelSize: 14 }
            }
        }
        onClicked: { home.searching = true; search.forceActiveFocus() }
        Keys.onReturnPressed: click()
    }
    GlassSurface {
        id: dock
        objectName: "dockGlass"
        host: home.host
        x: 12
        width: parent.width - 24
        height: home.compact ? 78 : 96
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 29
        radius: home.compact ? 27 : 32
        tintStrength: 0.25
        visible: !home.searching
        Row {
            anchors.centerIn: parent
            Repeater {
                model: home.pinned
                App { required property string modelData; name: modelData; docked: true }
            }
        }
    }
    KeyboardPanel {
        id: keyboard
        host: home.host
        field: search
        active: home.searching
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 34
        width: parent.width
        panelHeight: Math.min(244, home.height - (home.compact ? 108 : 120) - 86)
        onDone: { home.searching = false; search.clear() }
        onDismissed: { home.searching = false; search.clear() }
    }
}
