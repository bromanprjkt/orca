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
    readonly property bool settingDetail: about || networkPage
    required property var inventory
    required property var battery
    required property var connectivity
    required property var memory
    required property var packageOps
    required property var terminal
    readonly property var apps: terminal ? ["Berkas", "Paket Alpine", "Pengaturan", "Terminal"]
                                          : ["Berkas", "Paket Alpine", "Pengaturan"]
    property string page: ""
    property string panel: ""
    property string shownPage: ""
    property string shownPanel: ""
    property string exitEdge: "bottom"
    property var recents: []
    property date now: new Date()
    readonly property bool foreground: visible && visibility !== Window.Minimized
    readonly property bool dark: prefs.dark
    readonly property bool reduced: prefs.reduceMotion || memory.low
    readonly property bool opaque: prefs.reduceTransparency || memory.low
    readonly property bool animating: appMotion.running || panelMotion.running || edges.returning
    readonly property string clock: Qt.formatTime(now, prefs.twentyFour ? "HH:mm" : "h:mm AP")
    readonly property int gutter: width < 360 ? 16 : 22
    readonly property color ink: dark ? "#f3f7ff" : "#0a1e3b"
    readonly property color muted: dark ? "#b6c9e5" : "#415975"
    readonly property color accent: dark ? "#7fe3ff" : "#0059b0"
    readonly property color pressed: dark ? "#183856" : "#cce8ff"
    readonly property color surface: dark ? "#12253d" : "white"
    readonly property color base: dark ? "#081528" : "#edf3fb"
    readonly property real lift: edges.lift
    property real reveal: page ? 1 : 0
    property real cover: panel ? 1 : edges.pull
    width: Qt.platform.pluginName === "linuxfb" ? Screen.width : 390
    height: Qt.platform.pluginName === "linuxfb" ? Screen.height : 760
    minimumWidth: 300
    minimumHeight: 380
    visible: true
    title: page || "ORCA"
    color: "#051831"
    font.pixelSize: (width < 360 ? 16 : 17) + (prefs.largeText ? 2 : 0)

    Settings {
        id: prefs
        category: "display"
        property bool dark: false
        property bool twentyFour: true
        property bool reduceMotion: false
        property bool reduceTransparency: false
        property bool quiet: false
        property bool banners: true
        property bool largeText: false
        property int dimming: 0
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
    readonly property int dimming: Math.max(0, Math.min(45, prefs.dimming))
    function dim(value: int): void { prefs.dimming = Math.max(0, Math.min(45, value)) }
    readonly property alias notices: feed
    property int unread: 0
    property bool showingBanner: false
    property bool lowBattery: false
    ListModel { id: feed }
    function notify(origin: string, summary: string, destination: string, preview = false): void {
        if (feed.count >= 20) feed.remove(feed.count - 1)
        feed.insert(0, { origin, summary, destination, created: Date.now() })
        if (panel !== "notifications") unread = Math.min(feed.count, unread + 1)
        showingBanner = !panel && !quiet && banners && foreground && (preview || page !== destination)
        if (showingBanner) hideBanner.restart()
    }
    function openNotice(index: int): void {
        if (index < 0 || index >= feed.count) return
        const name = feed.get(index).destination
        unread = Math.max(0, unread - 1)
        showingBanner = false
        if (name === "Pusat Kontrol") openPanel("controls")
        else if (name !== page) launch(name)
        else closePanel()
    }
    function tryNotice(): void {
        notify("ORCA", "Notifikasi uji berhasil diterima.", "Pengaturan", true)
    }
    Timer { id: hideBanner; interval: 4500; onTriggered: shell.showingBanner = false }
    Connections {
        target: shell.battery
        function onChanged() {
            const percent = shell.battery.percent
            if (shell.battery.charging || percent > 25) shell.lowBattery = false
            else if (!shell.lowBattery && percent >= 0 && percent <= 20) {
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
        case "Pusat Kontrol": return "art/sliders.svg"
        case "Terminal": return "art/terminal.svg"
        default: return ""
        }
    }
    function shortName(name: string): string {
        return name === "Paket Alpine" ? "Paket" : name === "Pengaturan" ? "Setelan" : name
    }
    function launch(name: string, quick = false): void {
        if (apps.indexOf(name) < 0) return
        closePanel()
        if (reveal === 0) exitEdge = "bottom"
        if (!quick) recents = [name].concat(recents.filter(app => app !== name))
        shownPage = name
        page = name
        body.forceActiveFocus()
    }
    function showAbout(): void {
        if (page !== "Pengaturan") launch("Pengaturan")
        else closePanel()
        networkPage = false
        about = true
        body.forceActiveFocus()
    }
    function showNetwork(): void {
        if (page !== "Pengaturan") launch("Pengaturan")
        else closePanel()
        about = false
        networkPage = true
        body.forceActiveFocus()
    }
    function goHome(edge = "bottom"): void {
        closePanel()
        exitEdge = edge
        page = ""
        launcher.forceActiveFocus()
    }
    function back(edge = "bottom"): void {
        if (panel) closePanel()
        else if (about) about = false
        else if (networkPage) networkPage = false
        else if (page !== "Berkas" || inventory.folder === "." || !inventory.navigate("..")) goHome(edge)
    }
    function quickSwitch(direction: int): void {
        const count = recents.length
        if (!count) return
        const index = recents.indexOf(page)
        launch(recents[index < 0 ? 0 : (index + direction + count) % count], true)
    }
    function openPanel(name: string): void {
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
        if (foreground && page === "Berkas") inventory.showFiles()
        else if (foreground && page === "Paket Alpine") inventory.showPackages()
        else inventory.unload()
    }
    onPanelChanged: { showingBanner = false; now = new Date() }
    onPageChanged: { about = false; networkPage = false; showingBanner = false; if (page) syncInventory() }
    onForegroundChanged: {
        if (!foreground) showingBanner = false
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
        enabled: !shell.reduced
        NumberAnimation { id: appMotion; duration: 250; easing.type: Easing.OutCubic }
    }
    Behavior on cover {
        enabled: !shell.reduced && !edges.pulling
        NumberAnimation { id: panelMotion; duration: 220; easing.type: Easing.OutCubic }
    }
    Timer {
        interval: 60000 - (shell.now.getSeconds() * 1000 + shell.now.getMilliseconds()) + 30
        repeat: true
        running: shell.foreground
        onTriggered: shell.now = new Date()
    }
    Timer {
        interval: 60000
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
    Shortcut { sequence: "Alt+Up"; onActivated: shell.openPanel("recent") }
    Shortcut { sequence: "Alt+N"; onActivated: shell.openPanel("notifications") }
    Shortcut { sequence: "Alt+Down"; onActivated: shell.openPanel("controls") }
    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: shell.back()
        Image {
            id: wallpaper
            objectName: "wallpaper"
            anchors.fill: parent
            visible: !appFrame.visible || shell.reveal < 1 || shell.lift > 0 || edges.slide !== 0
                     || shell.cover > 0
            source: shell.foreground && (visible || !shell.memory.low) ? "art/tide.svg" : ""
            sourceSize.width: Math.min(900, Math.ceil(width * Screen.devicePixelRatio))
            sourceSize.height: Math.min(1800, Math.ceil(height * Screen.devicePixelRatio))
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
                        text: shell.about ? "Tentang ponsel" : shell.networkPage ? "Jaringan" : shell.shownPage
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
                        case "Pengaturan": return shell.about ? aboutPage : shell.networkPage ? networkDetail : settings
                        case "Berkas": return files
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
        Rectangle { anchors.fill: parent; color: "black"; opacity: shell.dimming / 100; visible: opacity > 0; enabled: false }
    }
    Component { id: aboutPage; AboutPhone { host: shell } }
    Component { id: networkDetail; NetworkSettings { host: shell } }
    Loader {
        anchors.fill: parent
        active: shell.booting
        z: 100
        sourceComponent: BootScreen { host: shell }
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
            spacing: 4
            Copy {
                Layout.fillWidth: true
                text: shell.inventory.folder === "." ? "Folder awal" : shell.inventory.folder
                maximumLineCount: 2
                elide: Text.ElideMiddle
                color: shell.muted
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Choice {
                    text: "Naik"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 72
                    visible: shell.inventory.folder !== "."
                    objectName: "up"
                    onClicked: shell.inventory.navigate("..")
                }
                Choice {
                    text: "Muat ulang"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 136
                    objectName: "refresh"
                    focus: true
                    onClicked: shell.inventory.refresh()
                }
            }
            ListView {
                id: browser
                objectName: "browser"
                // Page switches destroy this view. Avoid unfinished offscreen delegates.
                cacheBuffer: 0
                reuseItems: true
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 6
                model: shell.inventory.entries
                currentIndex: -1
                onModelChanged: { currentIndex = -1; positionViewAtBeginning() }
                keyNavigationEnabled: true
                delegate: Choice {
                    required property var modelData
                    required property int index
                    width: browser.width
                    objectName: "file-" + index
                    text: modelData.name
                    note: modelData.directory ? "Folder" : modelData.bytes + " byte"
                          + (browser.currentIndex === index ? "\nDiubah " + modelData.modified : "")
                    onClicked: {
                        if (modelData.directory) shell.inventory.navigate(modelData.name)
                        else browser.currentIndex = browser.currentIndex === index ? -1 : index
                    }
                }
                Status {
                    visible: browser.count === 0
                    text: shell.inventory.loading ? "Memuat berkas…" : shell.inventory.fileError || "Folder ini kosong. Muat ulang setelah menambah berkas."
                }
            }
            Pager {}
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
