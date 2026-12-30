pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: shell
    required property var systemInfo
    property bool booting: false
    property bool about: false
    property bool networkPage: false
    property bool pinPage: false
    property bool zonePage: false
    required property var zones
    property var screenLock: null
    property var appServices: null
    property var frameTiming: null
    property var deviceKeys: null
    readonly property bool screenOff: !!screenLock && screenLock.screenOff
    readonly property bool locked: !!screenLock && screenLock.locked
    readonly property bool settingDetail: about || networkPage || pinPage || zonePage
    required property var inventory
    required property var battery
    required property var connectivity
    required property var memory
    required property var packageOps
    required property var terminal
    readonly property var apps: ["Berkas"].concat(packageOps ? ["Paket Alpine"] : [], ["Pengaturan", "Kamera"],
                          appServices?.browserAvailable ? ["Firefox"] : [], terminal ? ["Terminal"] : [])
    property string page: ""
    property string panel: ""
    property string shownPage: ""
    property string shownPanel: ""
    property string exitEdge: "bottom"
    property var recents: []
    property date now: new Date()
    readonly property bool foreground: visible && visibility !== Window.Minimized && !screenOff
    readonly property bool dark: prefs.dark
    readonly property bool reduced: prefs.reduceMotion
    readonly property bool opaque: prefs.reduceTransparency || memory.low
    readonly property bool animating: appMotion.running || panelMotion.running || edges.returning
    readonly property bool motionActive: animating || edges.dragging
    onMotionActiveChanged: if (frameTiming) frameTiming.track(motionActive)
    onFrameTimingChanged: if (frameTiming) frameTiming.track(motionActive)
    readonly property string timezone: prefs.timezone
    readonly property string clock: timeAt(now.getTime())
    readonly property string today: zones.format(now.getTime(), timezone, "date")
    readonly property string zoneName: (timezone ? timezone.replace(/_/g, " ") : "Sistem") + " · " + zones.format(now.getTime(), timezone, "offset")
    function timeAt(ms: double): string {
        return zones.format(ms, timezone, twentyFour ? "HH:mm" : "h:mm AP")
    }
    function chooseZone(name: string): void {
        if (locked || !zonePage) return
        prefs.timezone = name
        prefs.setValue("timezone", name)
        prefs.sync()
        zonePage = false
    }
    readonly property int gutter: width < 360 ? 16 : 22
    readonly property color ink: dark ? "#f3f7ff" : "#0a1e3b"
    readonly property color muted: dark ? "#b6c9e5" : "#415975"
    readonly property color accent: dark ? "#7fe3ff" : "#0059b0"
    readonly property color pressed: dark ? "#183856" : "#cce8ff"
    readonly property color surface: dark ? "#12253d" : "white"
    readonly property color base: dark ? "#081528" : "#edf3fb"
    readonly property real lift: edges.lift
    property real reveal: page && !locked ? 1 : 0
    property real cover: locked ? 0 : panel ? 1 : edges.pull
    readonly property bool fullscreen: ["linuxfb", "eglfs"].includes(Qt.platform.pluginName)
    width: fullscreen ? Screen.width : 390
    height: fullscreen ? Screen.height : 760
    minimumWidth: 300
    minimumHeight: 380
    visible: true
    title: locked ? "ORCA" : page || "ORCA"
    color: "#051831"
    font.pixelSize: (width < 360 ? 16 : 17) + (prefs.largeText ? 2 : 0)

    Rectangle {
        objectName: "inputDiagnostic"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: shell.gutter
        anchors.bottomMargin: 64
        height: inputMessage.implicitHeight + 24
        radius: 16
        color: shell.surface
        border.color: shell.muted
        z: 1000
        visible: !!shell.systemInfo.inputStatus
        Text {
            id: inputMessage
            anchors.fill: parent
            anchors.margins: 12
            text: shell.systemInfo.inputStatus || ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.pixelSize: 14
            color: shell.ink
        }
    }

    Settings {
        id: prefs
        category: "display"
        property bool dark: false
        property bool twentyFour: true
        property string timezone: ""
        property bool reduceMotion: false
        property bool reduceTransparency: false
        property bool quiet: false
        property bool banners: true
        property bool largeText: false
    }
    function toggle(key: string): void {
        switch (key) {
        case "theme": prefs.dark = !prefs.dark; break
        case "format": prefs.twentyFour = !prefs.twentyFour; break
        case "motion": prefs.reduceMotion = !prefs.reduceMotion; break
        case "opacity": prefs.reduceTransparency = !prefs.reduceTransparency; break
        case "quiet": prefs.quiet = !prefs.quiet; break
        case "banners": prefs.banners = !prefs.banners; break
        case "largeText": prefs.largeText = !prefs.largeText; break
        default: return
        }
        prefs.sync()
    }
    readonly property bool motionSetting: prefs.reduceMotion
    readonly property bool opacitySetting: prefs.reduceTransparency
    readonly property bool twentyFour: prefs.twentyFour
    readonly property bool quiet: prefs.quiet
    readonly property bool banners: prefs.banners
    readonly property bool largeText: prefs.largeText
    readonly property alias notices: feed
    property int unread: 0
    property bool showingBanner: false
    property bool lowBattery: false
    ListModel { id: feed }
    function notify(origin: string, summary: string, destination: string, preview = false): void {
        if (feed.count >= 20) feed.remove(feed.count - 1)
        feed.insert(0, { origin, summary, destination, created: Date.now() })
        if (panel !== "notifications") unread = Math.min(feed.count, unread + 1)
        showingBanner = !panel && !quiet && banners && foreground && !locked && (preview || page !== destination)
        if (showingBanner) hideBanner.restart()
    }
    function openNotice(index: int): void {
        if (locked) return
        if (index < 0 || index >= feed.count) return
        const name = feed.get(index).destination
        unread = Math.max(0, unread - 1)
        showingBanner = false
        if (name === "Pusat Kontrol") openPanel("controls")
        else if (name !== page) launch(name)
        else closePanel()
    }
    function tryNotice(): void {
        if (locked) return
        notify("ORCA", "Notifikasi uji berhasil diterima.", "Pengaturan", true)
    }
    Timer { id: hideBanner; interval: 4500; onTriggered: shell.showingBanner = false }
    Connections {
        target: shell.battery
        function onChanged() {
            const percent = shell.battery.percent
            if (percent > 25) shell.lowBattery = false
            else if (!shell.battery.charging && !shell.lowBattery && percent >= 0 && percent <= 20) {
                shell.lowBattery = true
                shell.notify("Baterai", "Daya tersisa " + percent + "%. Sambungkan pengisi daya.", "Pusat Kontrol")
            }
        }
    }
    Connections {
        target: shell.packageOps
        function onChanged() {
            const last = shell.packageOps.last
            if (shell.packageOps.busy || !last.package) return
            const name = last.package.slice(0, 64)
            shell.notify("Paket Alpine", last.failed ? "Operasi gagal untuk " + name + "."
                         : name + (last.action === "add" ? " terpasang." : " dihapus."), "Paket Alpine")
        }
    }
    Connections {
        target: shell.terminal
        function onHistoryChanged() {
            if (shell.terminal.busy) return
            const rows = shell.terminal.history
            if (!rows.length) return
            const last = rows[rows.length - 1]
            shell.notify("Terminal", last.problem || (last.failed ? "Perintah gagal." : "Perintah selesai."), "Terminal")
        }
    }
    function icon(name: string): string {
        switch (name) {
        case "Berkas": return "art/files.svg"
        case "Paket Alpine": return "art/packages.svg"
        case "Pengaturan": return "art/settings.svg"
        case "Kamera": return "art/camera.svg"
        case "Firefox": return "art/browser.svg"
        case "Pusat Kontrol": return "art/sliders.svg"
        case "Terminal": return "art/terminal.svg"
        default: return ""
        }
    }
    function shortName(name: string): string {
        return name === "Paket Alpine" ? "Paket" : name === "Pengaturan" ? "Setelan" : name
    }
    function launch(name: string, quick = false): void {
        if (locked || apps.indexOf(name) < 0) return
        closePanel()
        if (name === "Firefox") {
            if (!appServices.openBrowser()) notify("Firefox", "Browser gagal dibuka.", "")
            return
        }
        if (reveal === 0) exitEdge = "bottom"
        if (!quick) recents = [name].concat(recents.filter(app => app !== name))
        shownPage = name
        page = name
        body.forceActiveFocus()
    }
    function showAbout(): void {
        if (locked) return
        zonePage = false
        if (page !== "Pengaturan") launch("Pengaturan")
        else closePanel()
        pinPage = false
        networkPage = false
        about = true
        body.forceActiveFocus()
    }
    function showNetwork(): void {
        if (locked) return
        zonePage = false
        if (page !== "Pengaturan") launch("Pengaturan")
        else closePanel()
        pinPage = false
        about = false
        networkPage = true
        body.forceActiveFocus()
    }
    function showPin(): void {
        if (locked || !screenLock) return
        zonePage = false
        if (page !== "Pengaturan") launch("Pengaturan")
        else closePanel()
        about = false
        networkPage = false
        pinPage = true
        body.forceActiveFocus()
    }
    function goHome(edge = "bottom"): void {
        if (locked) return
        closePanel()
        exitEdge = edge
        page = ""
        launcher.forceActiveFocus()
    }
    function back(edge = "bottom"): void {
        if (locked) return
        if (panel) closePanel()
        else if (about) about = false
        else if (networkPage) networkPage = false
        else if (pinPage) pinPage = false
        else if (zonePage) zonePage = false
        else if (page !== "Berkas" || inventory.folder === "." || !inventory.navigate("..")) goHome(edge)
    }
    function quickSwitch(direction: int): void {
        if (locked) return
        const count = recents.length
        if (!count) return
        const index = recents.indexOf(page)
        launch(recents[index < 0 ? 0 : (index + direction + count) % count], true)
    }
    function openPanel(name: string): void {
        if (locked) return
        if (name === "notifications") unread = 0
        shownPanel = name
        panel = name
        sheet.forceActiveFocus()
    }
    function closePanel(): void {
        if (!panel) return
        panel = ""
        if (page) body.forceActiveFocus()
        else launcher.forceActiveFocus()
    }
    function syncInventory(): void {
        if (!inventory) return
        if (foreground && !locked && page === "Berkas") inventory.showFiles()
        else if (foreground && !locked && page === "Paket Alpine") inventory.showPackages()
        else inventory.unload()
    }
    onPanelChanged: { showingBanner = false; now = new Date() }
    onPageChanged: { about = false; networkPage = false; pinPage = false; zonePage = false; showingBanner = false; if (page) syncInventory() }
    onLockedChanged: {
        if (locked) {
            page = ""
            shownPage = ""
            panel = ""
            shownPanel = ""
            recents = []
            showingBanner = false
            if (terminal && terminal.busy) terminal.cancel()
            if (appServices) appServices.cancelPending()
            syncInventory()
        } else {
            launcher.forceActiveFocus()
        }
    }
    onForegroundChanged: {
        if (!foreground) {
            showingBanner = false
            if (screenLock) screenLock.lock()
        }
        if (foreground && memory) {
            now = new Date()
            memory.sample()
        }
        syncInventory()
    }
    onRevealChanged: {
        if (reveal === 0 && !page) {
            shownPage = ""
            inventory.unload()
        }
    }
    Behavior on reveal {
        enabled: !shell.reduced && !shell.locked
        NumberAnimation { id: appMotion; duration: 250; easing.type: Easing.OutCubic }
    }
    Behavior on cover {
        enabled: !shell.reduced && !shell.locked && !edges.pulling
        NumberAnimation { id: panelMotion; duration: 220; easing.type: Easing.OutCubic }
    }
    Timer {
        interval: 60000 - (shell.now.getSeconds() * 1000 + shell.now.getMilliseconds()) + 30
        repeat: true
        running: shell.foreground
        onTriggered: shell.now = new Date()
    }
    Timer {
        interval: 10000
        repeat: true
        triggeredOnStart: true
        running: shell.foreground
        onTriggered: shell.battery.sample()
    }
    Timer {
        interval: 30000
        repeat: true
        running: shell.foreground
        onTriggered: shell.memory.sample()
    }
    Timer {
        interval: 15000
        repeat: true
        running: shell.foreground && !shell.locked && !shell.networkPage
        onTriggered: shell.connectivity.refresh()
    }
    Shortcut { sequence: "Alt+Up"; onActivated: shell.openPanel("recent") }
    Shortcut { sequence: "Alt+N"; onActivated: shell.openPanel("notifications") }
    Shortcut { sequence: "Alt+Down"; onActivated: shell.openPanel("controls") }
    FocusScope {
        anchors.fill: parent
        focus: !shell.locked
        visible: !shell.locked
        enabled: !shell.locked
        Keys.onEscapePressed: shell.back()
        Image {
            id: wallpaper
            objectName: "wallpaper"
            anchors.fill: parent
            visible: !shell.page || shell.reveal < 1 || shell.lift > 0 || edges.slide !== 0 || shell.cover > 0
            source: shell.foreground && (visible || !shell.memory.low) ? "art/tide.svg" : ""
            sourceSize.width: Math.ceil(width)
            sourceSize.height: Math.ceil(height)
            cache: false
            Rectangle { anchors.fill: parent; color: "#49041638"; visible: shell.dark }
        }
        Launcher {
            id: launcher
            anchors.fill: parent
            host: shell
            visible: wallpaper.visible && shell.cover < 1
            opacity: 1 - shell.cover
            enabled: !shell.page && !shell.panel
            focus: true
        }
        Rectangle {
            id: appFrame
            objectName: "appSurface"
            color: shell.base
            width: parent.width
            height: parent.height
            visible: shell.reveal > 0 && shell.cover < 1
            opacity: 1 - shell.cover
            enabled: shell.page !== "" && !shell.panel
            readonly property real exitX: shell.exitEdge === "right" ? width : 0
            readonly property real exitY: exitX ? 0 : shell.exitEdge === "top" ? -height : height
            x: Math.round(exitX * (1 - shell.reveal) + edges.slide)
            y: Math.round(exitY * (1 - shell.reveal) - shell.lift * 0.52)
            // On the software backend, slide by whole pixels instead of resampling text each frame.
            scale: shell.reduced || GraphicsInfo.api === GraphicsInfo.Software
                   ? 1 : 0.86 + 0.14 * shell.reveal - shell.lift / height * 0.39
            radius: shell.reveal < 1 || edges.slide || shell.lift ? 32 : 0
            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: shell.gutter
                anchors.rightMargin: shell.gutter
                anchors.topMargin: 48
                anchors.bottomMargin: 38
                spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Button {
                        id: homeButton
                        objectName: "home"
                        Accessible.name: shell.settingDetail ? "Kembali ke Pengaturan" : "Beranda"
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 44
                        Keys.onReturnPressed: click()
                        onClicked: shell.settingDetail ? shell.back() : shell.goHome()
                        background: Rectangle {
                            radius: 22
                            color: homeButton.down ? shell.pressed : shell.surface
                            border.color: homeButton.visualFocus ? shell.accent : "transparent"
                        }
                        contentItem: Label {
                            text: "‹"
                            color: shell.accent
                            font.pixelSize: 33
                            bottomPadding: 5
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Copy {
                        text: shell.about ? "Tentang ponsel" : shell.networkPage ? "Jaringan" : shell.pinPage ? "Kunci layar" : shell.zonePage ? "Zona waktu" : shell.shownPage
                        font.weight: Font.Bold
                        font.pixelSize: shell.font.pixelSize + 3
                        Layout.fillWidth: true
                        maximumLineCount: 1
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 13
                    }
                }
                Loader {
                    id: body
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    focus: true
                    sourceComponent: {
                        switch (shell.shownPage) {
                        case "Pengaturan": return shell.about ? aboutPage : shell.networkPage ? networkDetail : shell.pinPage ? pinDetail : shell.zonePage ? zoneDetail : settings
                        case "Berkas": return files
                        case "Kamera": return cameraPage
                        case "Paket Alpine": return packages
                        case "Terminal": return commandPage
                        default: return null
                        }
                    }
                }
            }
        }
        Loader {
            id: sheet
            anchors.fill: parent
            active: shell.cover > 0 || shell.panel !== ""
            enabled: !!shell.panel
            sourceComponent: Sheets { host: shell }
        }
        Button {
            id: banner
            objectName: "noticeBanner"
            visible: shell.showingBanner && feed.count > 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(430, parent.width - 28)
            // Keep the back button and status bar usable while a banner is present.
            y: shell.page ? 98 : 51
            padding: 15
            rightPadding: 55
            readonly property var latest: visible ? feed.get(0) : null
            Accessible.name: latest ? latest.origin + ", " + latest.summary : ""
            onClicked: shell.openNotice(0)
            Keys.onReturnPressed: click()
            background: Rectangle {
                color: banner.down ? shell.pressed : shell.surface
                radius: 20
                border.color: banner.visualFocus ? shell.accent : shell.pressed
            }
            Button {
                id: hide
                anchors.right: parent.right; anchors.rightMargin: 3
                anchors.verticalCenter: parent.verticalCenter
                objectName: "dismissBanner"
                width: 46; height: 46
                Accessible.name: "Sembunyikan banner"
                onClicked: shell.showingBanner = false
                Keys.onReturnPressed: click()
                background: Rectangle { radius: 23; color: hide.down || hide.visualFocus ? shell.pressed : "transparent" }
                contentItem: Label {
                    text: "×"; color: shell.muted; font.pixelSize: 24
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
            }
            contentItem: Column {
                spacing: 3
                Copy { text: banner.latest?.origin ?? ""; color: shell.accent; font.weight: Font.DemiBold }
                Copy { width: parent.width; text: banner.latest?.summary ?? ""; font.pixelSize: 15 }
            }
        }
        Edges {
            id: edges
            host: shell
            anchors.fill: parent
        }
    }
    Component { id: aboutPage; AboutPhone { host: shell } }
    Component { id: networkDetail; NetworkSettings { host: shell } }
    Component { id: pinDetail; PinPage { host: shell } }
    Component { id: zoneDetail; ZoneSettings { host: shell } }
    Component { id: cameraPage; CameraPage { host: shell } }
    Loader {
        anchors.fill: parent
        active: shell.locked && !shell.booting && !shell.screenOff
        focus: active
        z: 110
        sourceComponent: LockScreen { host: shell }
    }
    Loader {
        anchors.fill: parent
        active: shell.booting
        z: 100
        sourceComponent: BootScreen { host: shell }
    }
    Rectangle {
        objectName: "screenBlank"
        anchors.fill: parent
        visible: shell.screenOff
        color: "black"
        z: 2000
        MouseArea { anchors.fill: parent }
    }
    Rectangle {
        id: volumeNotice
        objectName: "volumeNotice"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 52
        width: Math.min(parent.width - 36, 320)
        height: volumeText.implicitHeight + 24
        color: shell.surface
        radius: 16
        visible: volumeTimer.running && !shell.screenOff
        z: 500
        Label {
            id: volumeText
            anchors.fill: parent
            anchors.margins: 12
            text: shell.deviceKeys?.volumeMessage ?? ""
            color: shell.ink
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
    }
    Timer { id: volumeTimer; interval: 1600 }
    Connections {
        target: shell.deviceKeys
        function onVolumeRequested() { volumeTimer.restart() }
    }
    component Copy: Label {
        color: shell.ink
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pixelSize: shell.font.pixelSize
    }
    component Choice: Button {
        id: control
        property string note: ""
        implicitHeight: Math.max(52, contentItem.implicitHeight + 22)
        horizontalPadding: 12
        verticalPadding: Math.max(0, (height - contentItem.implicitHeight) / 2)
        focusPolicy: Qt.StrongFocus
        Accessible.name: text + (note ? ", " + note : "")
        Keys.onReturnPressed: click()
        background: Rectangle {
            radius: 16
            color: control.down ? shell.pressed : shell.surface
            border.width: control.visualFocus ? 2 : 0
            border.color: shell.accent
        }
        contentItem: Column {
            spacing: 4
            Copy {
                width: parent.width
                text: control.text
                font.weight: Font.DemiBold
            }
            Copy {
                visible: text.length > 0
                width: parent.width
                text: control.note
                color: shell.muted
                font.pixelSize: shell.font.pixelSize - 2
            }
        }
    }
    component Status: Copy {
        anchors.centerIn: parent
        width: parent.width - 28
        horizontalAlignment: Text.AlignHCenter
        color: shell.muted
    }

    Component {
        id: commandPage
        ColumnLayout {
            spacing: 8
            Copy {
                Layout.fillWidth: true
                color: shell.muted
                text: "Perintah berjalan di komputer ini dengan hak akun Anda."
            }
            ListView {
                id: results
                onMovingChanged: if (shell.frameTiming) shell.frameTiming.scrolling(results, moving)
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 16
                model: shell.terminal.history
                onContentHeightChanged: positionViewAtEnd()
                ScrollBar.vertical: ScrollBar {}
                delegate: Column {
                    id: result
                    required property var modelData
                    required property int index
                    width: results.width - 14
                    spacing: 5
                    Copy {
                        width: parent.width
                        font.family: "monospace"
                        text: "$ " + result.modelData.command
                        color: shell.accent
                    }
                    Copy {
                        width: parent.width
                        font.family: "monospace"
                        objectName: "terminal-output-" + result.index
                        text: result.modelData.output
                        visible: text.length > 0
                    }
                    Copy {
                        width: parent.width
                        color: shell.muted
                        objectName: "terminal-status-" + result.index
                        font.pixelSize: 15
                        text: result.modelData.pending ? "Sedang berjalan"
                             : result.modelData.problem || (result.modelData.failed
                                 ? "Gagal dengan kode " + result.modelData.code : "Selesai")
                    }
                }
                Status {
                    visible: results.count === 0
                    text: "Ketik perintah singkat, misalnya pwd. Batas waktu 10 detik."
                }
            }
            TextField {
                id: command
                objectName: "command"
                Layout.fillWidth: true
                Layout.minimumHeight: 50
                maximumLength: 1024
                focus: true
                font.family: "monospace"
                font.pixelSize: shell.font.pixelSize
                color: shell.ink
                placeholderText: "Perintah /bin/sh"
                placeholderTextColor: shell.muted
                Accessible.name: "Perintah lokal"
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                background: Rectangle {
                    color: shell.pressed
                    radius: 15
                    border.color: shell.accent
                    border.width: command.activeFocus ? 2 : 0
                }
                function submit(): void {
                    if (shell.terminal.run(text)) clear()
                    forceActiveFocus()
                }
                onAccepted: submit()
            }
            RowLayout {
                Layout.fillWidth: true
                Choice {
                    objectName: "clearHistory"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 118
                    visible: results.count > 0 && !shell.terminal.busy
                    text: "Bersihkan"
                    onClicked: shell.terminal.clear()
                }
                Choice {
                    objectName: "submitCommand"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 118
                    text: shell.terminal.busy ? "Batalkan" : "Jalankan"
                    enabled: shell.terminal.busy || command.text.trim().length > 0
                    opacity: enabled ? 1 : 0.5
                    onClicked: {
                        if (shell.terminal.busy) shell.terminal.cancel()
                        else command.submit()
                    }
                }
            }
        }
    }
    Component {
        id: settings
        Preferences { host: shell }
    }
    component Pager: RowLayout {
        visible: shell.inventory.hasNext || shell.inventory.pageIndex > 0
        Layout.fillWidth: true
        Choice {
            Layout.fillWidth: true
            Layout.minimumWidth: 94
            text: "Kembali"
            objectName: "previousPage"
            enabled: !shell.inventory.loading && shell.inventory.pageIndex > 0
            opacity: enabled ? 1 : 0.45
            onClicked: shell.inventory.turn(-1)
        }
        Copy { text: String(shell.inventory.pageIndex + 1) }
        Choice {
            Layout.fillWidth: true
            Layout.minimumWidth: 112
            text: "Berikutnya"
            objectName: "nextPage"
            enabled: shell.inventory.hasNext
            opacity: enabled ? 1 : 0.45
            onClicked: shell.inventory.turn(1)
        }
    }
    Component {
        id: files
        ColumnLayout {
            id: filePage
            property bool adding: false
            property bool confirming: false
            property string folderError: ""
            readonly property var selection: browser.currentIndex >= 0 ? shell.inventory.entries[browser.currentIndex] : null
            readonly property bool selectedApk: !!selection && !selection.directory && selection.name.toLowerCase().endsWith(".apk")
            spacing: 6
            function formatSize(bytes: real): string {
                if (bytes >= 1048576) return (bytes / 1048576).toFixed(1) + " MiB"
                if (bytes >= 1024) return (bytes / 1024).toFixed(1) + " KiB"
                return bytes + " byte"
            }
            function closeKeyboard(): void {
                keyboard.active = false
                search.focus = false
            }
            function enterFolder(name: string): void {
                if (shell.inventory.navigate(name)) {
                    search.text = ""
                    closeKeyboard()
                }
            }
            function saveFolder(): void {
                if (shell.inventory.createFolder(search.text.trim())) {
                    adding = false
                    search.text = ""
                    closeKeyboard()
                } else {
                    folderError = "Folder gagal dibuat. Periksa nama dan izin tulis."
                }
            }
            onSelectedApkChanged: confirming = false
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Choice {
                    text: "↑"
                    Accessible.name: "Naik ke folder induk"
                    Layout.preferredWidth: 46
                    visible: shell.inventory.folder !== "."
                    objectName: "up"
                    onClicked: filePage.enterFolder("..")
                }
                Copy {
                    Layout.fillWidth: true
                    text: shell.inventory.folder === "." ? "Folder awal" : shell.inventory.folder
                    maximumLineCount: 1
                    elide: Text.ElideMiddle
                    font.weight: Font.DemiBold
                }
                Choice {
                    text: "↻"
                    Accessible.name: "Muat ulang folder"
                    Layout.preferredWidth: 46
                    objectName: "refresh"
                    visible: !filePage.adding
                    onClicked: shell.inventory.refresh()
                }
                Choice {
                    text: filePage.adding ? "Batal" : "+ Folder"
                    Accessible.name: filePage.adding ? "Batal" : "Buat folder baru"
                    Layout.preferredWidth: filePage.adding ? 80 : shell.font.pixelSize * 6
                    objectName: "newFolder"
                    onClicked: {
                        filePage.adding = !filePage.adding
                        filePage.folderError = ""
                        search.text = filePage.adding ? "" : shell.inventory.search
                        if (filePage.adding) {
                            search.forceActiveFocus()
                            keyboard.active = true
                        } else filePage.closeKeyboard()
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                TextField {
                    id: search
                    objectName: "fileSearch"
                    Layout.fillWidth: true
                    Layout.minimumHeight: 46
                    Component.onCompleted: text = shell.inventory.search
                    placeholderText: filePage.adding ? "Nama folder baru" : "Cari di folder ini"
                    Accessible.name: placeholderText
                    color: shell.ink
                    placeholderTextColor: shell.muted
                    maximumLength: filePage.adding ? 128 : 96
                    font.pixelSize: shell.font.pixelSize
                    leftPadding: 12
                    background: Rectangle {
                        radius: 14; color: shell.surface
                        border.width: search.activeFocus ? 2 : 0
                        border.color: shell.accent
                    }
                    TapHandler { onTapped: { search.forceActiveFocus(); keyboard.active = true } }
                    onTextChanged: {
                        filePage.folderError = ""
                        if (!filePage.adding) filter.restart()
                    }
                    onAccepted: {
                        if (filePage.adding) filePage.saveFolder()
                        else filePage.closeKeyboard()
                    }
                    onActiveFocusChanged: if (!activeFocus) keyboard.active = false
                }
                Choice {
                    text: filePage.adding ? "Buat" : "×"
                    Accessible.name: filePage.adding ? "Buat folder" : "Hapus pencarian"
                    objectName: filePage.adding ? "createFolder" : "clearFilesSearch"
                    visible: filePage.adding || search.text.length > 0
                    enabled: search.text.trim().length > 0
                    Layout.preferredWidth: filePage.adding ? 62 : 46
                    onClicked: {
                        if (filePage.adding) filePage.saveFolder()
                        else search.text = ""
                    }
                }
            }
            Timer {
                id: filter
                interval: 160
                onTriggered: if (!filePage.adding) shell.inventory.setSearch(search.text)
            }
            Copy {
                Layout.fillWidth: true
                text: filePage.folderError
                visible: text.length > 0
                color: shell.muted
            }
            Loader {
                id: keyboard
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: false
                visible: active
                sourceComponent: SearchKeys { host: shell; field: search; onDone: filePage.closeKeyboard() }
            }
            ListView {
                id: browser
                onMovingChanged: if (shell.frameTiming) shell.frameTiming.scrolling(browser, moving)
                objectName: "browser"
                cacheBuffer: 0
                reuseItems: true
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !keyboard.active && !filePage.adding && !filePage.confirming
                clip: true
                spacing: 4
                model: shell.inventory.entries
                currentIndex: -1
                onModelChanged: { currentIndex = -1; filePage.confirming = false; positionViewAtBeginning() }
                keyNavigationEnabled: true
                ScrollBar.vertical: ScrollBar {}
                delegate: Choice {
                    required property var modelData
                    required property int index
                    width: browser.width
                    objectName: "file-" + index
                    text: modelData.name
                    note: modelData.directory ? "Folder" : filePage.formatSize(modelData.bytes)
                          + (browser.currentIndex === index ? "\nDiubah " + modelData.modified.replace("T", " ") : "")
                    onClicked: {
                        if (modelData.directory) filePage.enterFolder(modelData.name)
                        else browser.currentIndex = browser.currentIndex === index ? -1 : index
                    }
                }
                Status {
                    visible: browser.count === 0
                    text: shell.inventory.loading ? "Memuat berkas…" : shell.inventory.fileError
                          || (shell.inventory.search ? "Tidak ada hasil di folder ini." : "Folder ini kosong.")
                }
            }
            Item { Layout.fillHeight: true; visible: filePage.adding && !keyboard.active || filePage.confirming }
            Copy {
                Layout.fillWidth: true
                visible: !keyboard.active && filePage.selectedApk && text.length > 0
                text: filePage.confirming && filePage.selection ? "Pasang " + filePage.selection.name + "? Gunakan APK dari sumber yang Anda percaya."
                      : shell.appServices?.androidMessage
                      || (shell.appServices?.androidAvailable ? "" : "Pemasangan APK memerlukan sesi Waydroid yang siap.")
                color: shell.muted
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            RowLayout {
                Layout.fillWidth: true
                visible: filePage.selectedApk && !keyboard.active && !!shell.appServices?.androidAvailable
                Choice {
                    text: "Batal"
                    visible: filePage.confirming
                    Layout.fillWidth: true
                    onClicked: filePage.confirming = false
                }
                Choice {
                    text: shell.appServices?.androidBusy ? "Memeriksa…" : "Pasang APK"
                    objectName: filePage.confirming ? "confirmApk" : "installApk"
                    enabled: !shell.appServices?.androidBusy
                    Layout.fillWidth: true
                    onClicked: {
                        if (!filePage.confirming) filePage.confirming = true
                        else {
                            filePage.confirming = false
                            shell.appServices.installApk(filePage.selection.name)
                        }
                    }
                }
            }
            Pager { visible: browser.visible && (shell.inventory.hasNext || shell.inventory.pageIndex > 0) }
        }
    }
    Component {
        id: packages
        ColumnLayout {
            spacing: 8
            TextField {
                id: packageInput
                objectName: "packageInput"
                Layout.fillWidth: true
                Layout.minimumHeight: 50
                visible: !!shell.packageOps
                placeholderText: "nama paket, mis. jq"
                Accessible.name: "Nama paket Alpine"
                font.pixelSize: shell.font.pixelSize
                color: shell.ink
                placeholderTextColor: shell.muted
                background: Rectangle {
                    color: shell.pressed
                    radius: 15
                    border.color: shell.accent
                    border.width: packageInput.activeFocus ? 2 : 0
                }
                onAccepted: if (shell.packageOps) shell.packageOps.install(text)
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: !!shell.packageOps
                Choice {
                    objectName: "installPackage"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 100
                    text: "Pasang"
                    enabled: !!shell.packageOps && !shell.packageOps.busy
                    opacity: enabled ? 1 : 0.5
                    onClicked: shell.packageOps.install(packageInput.text)
                }
                Choice {
                    objectName: "removePackage"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 100
                    text: "Hapus"
                    enabled: !!shell.packageOps && !shell.packageOps.busy
                            && packageInput.text.trim().length > 0
                    opacity: enabled ? 1 : 0.5
                    onClicked: shell.packageOps.remove(packageInput.text)
                }
            }
            Copy {
                id: packageStatus
                objectName: "packageStatus"
                Accessible.role: Accessible.StatusBar
                Layout.fillWidth: true
                visible: !!shell.packageOps && shell.packageOps.last.package !== undefined
                text: {
                    if (!shell.packageOps)
                        return ""
                    const last = shell.packageOps.last
                    if (last.package === undefined)
                        return ""
                    if (last.pending)
                        return (last.action === "add" ? "Memasang " : "Menghapus ") + last.package
                    if (last.failed)
                        return last.problem || ("Gagal dengan kode " + last.code)
                    return last.package + (last.action === "add" ? " terpasang." : " dihapus.")
                }
                color: shell.muted
                font.pixelSize: shell.font.pixelSize - 1
                maximumLineCount: 2
            }
            ListView {
                id: list
                onMovingChanged: if (shell.frameTiming) shell.frameTiming.scrolling(list, moving)
                Layout.fillHeight: true
                Layout.fillWidth: true
                onModelChanged: { currentIndex = -1; positionViewAtBeginning() }
                objectName: "packages"
                cacheBuffer: 0
                reuseItems: true
                clip: true
                spacing: 6
                focus: true
                currentIndex: -1
                model: shell.inventory.packages
                delegate: Choice {
                    required property var modelData
                    required property int index
                    objectName: "package-" + index
                    width: list.width
                    text: modelData.P
                    note: modelData.V + (list.currentIndex === index ? "\n" + [modelData.T, modelData.A, modelData.L].filter(Boolean).join("\n") : "")
                    onClicked: list.currentIndex = list.currentIndex === index ? -1 : index
                }
                Status {
                    visible: list.count === 0
                    text: shell.inventory.loading ? "Memuat paket…" : shell.inventory.packageError || "Database ini belum berisi paket."
                }
            }
            Pager {}
            Connections {
                target: shell.packageOps
                function onChanged() {
                    if (shell.packageOps && !shell.packageOps.busy
                        && shell.packageOps.last.package !== undefined)
                        shell.inventory.refresh()
                }
            }
        }
    }
}
