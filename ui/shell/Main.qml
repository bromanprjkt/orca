pragma ComponentBehavior: Bound
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: shell
    required property var systemInfo
    property var graphicsInfo: ({api: "unknown", message: "Renderer belum tersedia."})
    property bool booting: false
    property bool about: false
    property bool networkPage: false
    property string networkSection: "all"
    property bool pinPage: false
    property bool zonePage: false
    required property var zones
    property var screenLock: null
    property var appServices: null
    property var waylandHost: null
    readonly property bool nativeApplication: !!waylandHost && shownPage === "Firefox"
    readonly property bool externalInput: !!waylandHost && page === "Firefox" && foreground && !locked && !panel
    onExternalInputChanged: if (waylandHost) waylandHost.inputActive = externalInput
    property var frameTiming: null
    property var deviceKeys: null
    property var displayBrightness: null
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
    property var previews: ({})
    property int previewEpoch: 0
    property int pageRevision: 0
    property bool previewPending: false
    property rect launchBounds: Qt.rect(width / 2 - 30, height - 100, 60, 60)
    property rect returnBounds: launchBounds
    property var appOrigins: ({})
    property bool iconTransition: false
    property bool restoringRecent: false
    property bool keyboardAnimating: false
    property bool secureAnimating: false
    property string unlockDestination: ""
    property date now: new Date()
    readonly property bool foreground: visible && visibility !== Window.Minimized && !screenOff
    readonly property bool inspectingRadios: foreground && !locked && (panel === "controls" || networkPage && !panel)
    onInspectingRadiosChanged: connectivity.radios.inspect(inspectingRadios)
    readonly property bool dark: prefs.dark
    readonly property bool reduced: prefs.reduceMotion
    readonly property bool opaque: prefs.reduceTransparency || memory.low
    readonly property bool spatialMotion: !reduced && !memory.low && appFrame.GraphicsInfo.api !== GraphicsInfo.Software && appFrame.GraphicsInfo.api !== GraphicsInfo.Unknown
    readonly property QtObject motion: QtObject {
        readonly property int appOpen: 380
        readonly property int appClose: 300
        readonly property int panel: 320
        readonly property int keyboard: 260
        readonly property int detail: 240
        readonly property int feedback: 110
        readonly property var curve: [0.2, 0.88, 0.22, 1, 1, 1]
    }
    readonly property bool animating: appMotion.running || panelMotion.running || bannerMotion.running
        || detailMotion.running || keyboardAnimating || secureAnimating || edges.returning || volumeOverlay.animating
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
    readonly property color ink: dark ? "#f5f5f7" : "#17171b"
    readonly property color muted: dark ? "#aeaeb7" : "#62626c"
    readonly property color accent: dark ? "#69b2ff" : "#0066cc"
    readonly property color pressed: dark ? "#343438" : "#e3e3eb"
    readonly property color surface: dark ? "#1c1c1f" : "#ffffff"
    readonly property color base: dark ? "#000000" : "#f2f2f7"
    readonly property color separator: dark ? "#38383d" : "#d9d9e1"
    readonly property real lift: edges.lift
    property real reveal: page && !locked ? 1 : 0
    property real cover: locked ? 0 : panel ? 1 : edges.pull
    readonly property bool fullscreen: ["linuxfb", "eglfs"].includes(Qt.platform.pluginName)
    width: fullscreen ? Screen.width : 390
    height: fullscreen ? Screen.height : 844
    minimumWidth: 300
    minimumHeight: 380
    visible: true
    title: locked ? "ORCA" : page || "ORCA"
    color: "#172627"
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
        property bool dark: true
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
    Connections { target: feed; function onCountChanged() { shell.unread = Math.min(shell.unread, feed.count) } }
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
        case "Berkas": return "art/app-files.svg"
        case "Paket Alpine": return "art/app-packages.svg"
        case "Pengaturan": return "art/app-settings.svg"
        case "Kamera": return "art/app-camera.svg"
        case "Firefox": return "art/app-browser.svg"
        case "Pusat Kontrol": return "art/sliders.svg"
        case "Terminal": return "art/app-terminal.svg"
        default: return ""
        }
    }
    function shortName(name: string): string {
        return name === "Paket Alpine" ? "Paket" : name === "Pengaturan" ? "Setelan" : name
    }
    function rememberPage(): void {
        const name = page
        if (!name || name === "Terminal" || pinPage || locked || !foreground || memory.low
            || previewPending || motionActive || reveal < 1 || cover > 0) return
        const epoch = previewEpoch
        const revision = pageRevision
        const ratio = appFrame.width / appFrame.height
        const factor = Math.min(400 / appFrame.width, 860 / appFrame.height)
        const size = Qt.size(Math.round(appFrame.width * factor), Math.round(appFrame.height * factor))
        previewPending = true
        const requested = appFrame.grabToImage(result => {
            if (epoch !== previewEpoch) return
            previewPending = false
            if (locked || pinPage || memory.low || revision !== pageRevision || page !== name || !recents.includes(name)) return
            const next = {}
            const order = [name].concat(recents.filter(app => app !== name)).slice(0, 4)
            for (const app of order) {
                if (app === name) next[app] = { url: result.url, grab: result, ratio }
                else if (previews[app]) next[app] = previews[app]
            }
            previews = next
        }, size)
        if (!requested) previewPending = false
    }
    function refreshPreview(): void {
        pageRevision++
        if (previewTimer) previewTimer.restart()
    }
    function clearPreviews(): void {
        previewEpoch++
        previewPending = false
        previews = {}
    }
    function forgetRecent(name: string): void {
        recents = recents.filter(app => app !== name)
        const next = Object.assign({}, previews)
        delete next[name]
        previews = next
    }
    function launch(name: string, quick = false, origin = null, rememberOrigin = false): void {
        if (locked || apps.indexOf(name) < 0) return
        if (origin) {
            launchBounds = origin.mapToItem(shell.contentItem, 0, 0, origin.width, origin.height)
            if (rememberOrigin) {
                const next = Object.assign({}, appOrigins)
                next[name] = launchBounds
                appOrigins = next
            }
            returnBounds = appOrigins[name] || Qt.rect(width / 2 - 30, height - 100, 60, 60)
            iconTransition = true
            restoringRecent = panel === "recent"
        } else {
            iconTransition = false
            restoringRecent = false
        }
        closePanel()
        if (name === "Firefox") {
            if (!appServices.openBrowser()) {
                notify("Firefox", "Browser gagal dibuka.", "")
                return
            }
            if (!waylandHost) return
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
    function showNetwork(section = "all"): void {
        if (locked) return
        networkSection = section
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
        if (iconTransition) launchBounds = returnBounds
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
        if (name === "recent") rememberPage()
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
    onAboutChanged: refreshPreview()
    onWidthChanged: refreshPreview()
    onHeightChanged: refreshPreview()
    onNetworkPageChanged: refreshPreview()
    onNetworkSectionChanged: refreshPreview()
    onPinPageChanged: refreshPreview()
    onZonePageChanged: refreshPreview()
    onCoverChanged: if (cover === 0) {
        restoringRecent = false
        if (page) previewTimer.restart()
    }
    onPanelChanged: { showingBanner = false; now = new Date() }
    onPageChanged: { refreshPreview(); about = false; networkPage = false; pinPage = false; zonePage = false; showingBanner = false; if (page) syncInventory() }
    onLockedChanged: {
        if (locked) {
            page = ""
            shownPage = ""
            panel = ""
            shownPanel = ""
            recents = []
            appOrigins = {}
            iconTransition = false
            restoringRecent = false
            clearPreviews()
            unlockDestination = ""
            showingBanner = false
            if (terminal && terminal.busy) terminal.cancel()
            if (appServices) appServices.cancelPending()
            syncInventory()
        } else {
            launcher.forceActiveFocus()
            const destination = unlockDestination
            unlockDestination = ""
            if (destination) Qt.callLater(() => shell.launch(destination))
        }
    }
    Connections {
        target: shell.memory
        function onChanged() {
            if (shell.memory.low) {
                shell.clearPreviews()
            }
        }
    }
    Connections {
        target: shell.inventory
        function onChanged() {
            if (!shell.inventory.loading && ["Berkas", "Paket Alpine"].includes(shell.page)) shell.refreshPreview()
        }
    }
    onForegroundChanged: {
        if (!foreground) {
            showingBanner = false
            clearPreviews()
            if (screenLock) screenLock.lock()
        }
        if (foreground && memory) {
            now = new Date()
            memory.sample()
        }
        syncInventory()
    }
    onRevealChanged: {
        if (reveal === 1 && page) previewTimer.restart()
        if (reveal === 0 && !page) {
            shownPage = ""
            inventory.unload()
        }
    }
    Timer { id: previewTimer; interval: 120; onTriggered: shell.rememberPage() }
    Behavior on reveal {
        enabled: !shell.reduced && !shell.locked
        NumberAnimation {
            id: appMotion
            duration: shell.page ? shell.motion.appOpen : shell.motion.appClose
            easing.type: Easing.BezierSpline
            easing.bezierCurve: shell.motion.curve
        }
    }
    Behavior on cover {
        enabled: !shell.reduced && !shell.locked && !edges.pulling
        NumberAnimation { id: panelMotion; duration: shell.motion.panel; easing.type: Easing.BezierSpline; easing.bezierCurve: shell.motion.curve }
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
        Wallpaper {
            id: wallpaper
            objectName: "wallpaper"
            anchors.fill: parent
            visible: !shell.opaque || !shell.page || shell.reveal < 1 || shell.lift > 0 || edges.slide !== 0 || shell.cover > 0
            active: shell.foreground && (visible || !shell.memory.low)
        }
        Launcher {
            id: launcher
            anchors.fill: parent
            host: shell
            visible: (!shell.page || shell.reveal < 1 || shell.lift > 0 || edges.slide !== 0) && shell.cover < 1
            opacity: 1 - shell.cover
            enabled: !shell.page && !shell.panel
            scale: shell.spatialMotion ? 1 - 0.035 * shell.reveal : 1
            focus: true
        }
        GlassSurface {
            id: appFrame
            objectName: "appSurface"
            host: shell
            light: !shell.dark
            edgeLighting: false
            tintStrength: shell.dark ? 0.87 : 0.88
            width: parent.width
            height: parent.height
            visible: shell.reveal > 0 && shell.cover < 1
            readonly property real progress: shell.restoringRecent ? 1 - shell.cover : shell.reveal
            readonly property bool fromIcon: shell.spatialMotion && shell.iconTransition
            readonly property real scaleX: fromIcon ? shell.launchBounds.width / width + (1 - shell.launchBounds.width / width) * progress
                                                  : shell.spatialMotion ? 0.9 + 0.1 * progress : 1
            readonly property real scaleY: fromIcon ? shell.launchBounds.height / height + (1 - shell.launchBounds.height / height) * progress : scaleX
            opacity: (1 - shell.cover) * Math.min(1, shell.reveal * 5)
            enabled: shell.page !== "" && !shell.panel
            readonly property real exitX: shell.exitEdge === "right" ? width : 0
            readonly property real exitY: exitX ? 0 : shell.exitEdge === "top" ? -height : height
            x: Math.round((fromIcon ? shell.launchBounds.x + shell.launchBounds.width / 2 - width / 2 : exitX) * (1 - progress) + edges.slide)
            y: Math.round((fromIcon ? shell.launchBounds.y + shell.launchBounds.height / 2 - height / 2 : exitY) * (1 - progress) - shell.lift * 0.52)
            // On the software backend, slide by whole pixels instead of resampling text each frame.
            transform: Scale {
                origin.x: appFrame.width / 2
                origin.y: appFrame.height / 2
                xScale: appFrame.scaleX - (shell.spatialMotion ? shell.lift / appFrame.height * 0.39 : 0)
                yScale: appFrame.scaleY - (shell.spatialMotion ? shell.lift / appFrame.height * 0.39 : 0)
            }
            radius: progress < 1 || edges.slide || shell.lift ? 32 : 0
            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: shell.nativeApplication ? 0 : shell.gutter
                anchors.rightMargin: shell.nativeApplication ? 0 : shell.gutter
                anchors.topMargin: 48
                anchors.bottomMargin: shell.nativeApplication ? 34 : 38
                spacing: shell.nativeApplication ? 0 : 10
                RowLayout {
                    visible: !shell.nativeApplication
                    Layout.fillWidth: true
                    spacing: 4
                    Layout.preferredHeight: 44
                    Button {
                        id: homeButton
                        objectName: "home"
                        Accessible.name: shell.settingDetail ? "Kembali ke Pengaturan" : "Beranda"
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 44
                        Keys.onReturnPressed: click()
                        onClicked: shell.settingDetail ? shell.back() : shell.goHome()
                        background: GlassSurface { host: shell; light: !shell.dark; radius: 22; tintStrength: 0.65; pressed: homeButton.down; highlighted: homeButton.visualFocus }
                        contentItem: Item {
                            UiSymbol { name: "chevron-left"; color: shell.accent; width: 20; height: 24; anchors.centerIn: parent }
                        }
                    }
                    Copy {
                        text: shell.about ? "Tentang ponsel" : shell.networkPage
                              ? ({wifi: "Wi-Fi", bt: "Bluetooth", cell: "Seluler"}[shell.networkSection] || "Jaringan")
                              : shell.pinPage ? "Kunci layar" : shell.zonePage ? "Zona waktu"
                              : shell.shownPage === "Pengaturan" ? "" : shell.shownPage
                        font.weight: Font.DemiBold
                        font.pixelSize: shell.font.pixelSize
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        maximumLineCount: 1
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 13
                    }
                    Item { Layout.preferredWidth: homeButton.width; Layout.preferredHeight: 1 }
                }
                Loader {
                    id: body
                    property real appearance: 1
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    focus: true
                    opacity: appearance
                    transform: Translate { x: Math.round((1 - body.appearance) * 28) }
                    onLoaded: {
                        if (!shell.nativeApplication && shell.reveal === 1 && !shell.reduced && !shell.restoringRecent) detailMotion.restart()
                    }
                    NumberAnimation {
                        id: detailMotion
                        target: body
                        property: "appearance"
                        from: 0
                        to: 1
                        duration: shell.motion.detail
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: shell.motion.curve
                    }
                    sourceComponent: {
                        switch (shell.shownPage) {
                        case "Pengaturan": return shell.about ? aboutPage : shell.networkPage ? networkDetail : shell.pinPage ? pinDetail : shell.zonePage ? zoneDetail : settings
                        case "Berkas": return files
                        case "Kamera": return cameraPage
                        case "Paket Alpine": return packages
                        case "Terminal": return commandPage
                        case "Firefox": return browserPage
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
            property real entrance: shell.showingBanner ? 0 : 1
            readonly property var latest: feed.count > 0 ? feed.get(0) : null
            visible: feed.count > 0 && (shell.showingBanner || entrance < 1)
            enabled: shell.showingBanner
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(430, parent.width - 24)
            y: Math.round((shell.page ? 98 : 51) - entrance * (height + 110))
            opacity: 1 - entrance
            implicitHeight: Math.max(82, contentItem.implicitHeight + 26)
            padding: 13
            Accessible.name: latest ? latest.origin + ", " + latest.summary : ""
            Accessible.description: "Usap ke atas untuk menyembunyikan notifikasi."
            onClicked: shell.openNotice(0)
            Keys.onReturnPressed: click()
            Keys.onDeletePressed: shell.showingBanner = false
            scale: shell.spatialMotion ? 1 - entrance * 0.035 : 1
            Behavior on entrance { enabled: !shell.reduced; NumberAnimation { id: bannerMotion; duration: 280; easing.type: Easing.BezierSpline; easing.bezierCurve: shell.motion.curve } }
            background: GlassSurface {
                host: shell
                light: !shell.dark
                radius: 26
                pressed: banner.down
                highlighted: banner.visualFocus
                tintStrength: 0.76
                motionOffset: banner.entrance
            }
            contentItem: RowLayout {
                spacing: 11
                Image {
                    objectName: "bannerAppIcon"
                    source: shell.icon(banner.latest?.destination ?? "") || "art/app-settings.svg"
                    sourceSize: Qt.size(44, 44)
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 42
                    Layout.alignment: Qt.AlignTop
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Label { Layout.fillWidth: true; text: banner.latest?.origin ?? ""; color: shell.ink; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                        Label { text: "sekarang"; color: shell.muted; font.pixelSize: 11 }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: banner.latest?.summary ?? ""
                        color: shell.ink
                        font.pixelSize: 15
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                }
            }
            DragHandler {
                target: null
                xAxis.enabled: false
                onActiveTranslationChanged: if (activeTranslation.y < -32) shell.showingBanner = false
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
    VolumeOverlay {
        id: volumeOverlay
        host: shell
        z: 500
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
        background: GlassSurface {
            host: shell
            light: !shell.dark
            radius: 16
            pressed: control.down
            highlighted: control.visualFocus
            tintStrength: 0.7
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
            id: commands
            property bool keyboardOpen: false
            spacing: 8
            Copy {
                Layout.fillWidth: true
                color: shell.muted
                visible: !commands.keyboardOpen
                text: "Setiap perintah memakai shell baru dengan hak akun Anda."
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
                TapHandler { onTapped: commands.keyboardOpen = true }
            }
            RowLayout {
                Layout.fillWidth: true
                Choice {
                    objectName: "terminalKeyboard"
                    Layout.minimumWidth: 44
                    text: "⌨"
                    Accessible.name: "Papan ketik terminal"
                    onClicked: {
                        commands.keyboardOpen = !commands.keyboardOpen
                        if (commands.keyboardOpen) command.forceActiveFocus()
                    }
                }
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
            KeyboardPanel {
                host: shell
                field: command
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                active: commands.keyboardOpen && shell.page === "Terminal" && !shell.locked && !shell.panel
                actionText: "Jalankan"
                panelHeight: Math.min(244, Math.max(176, shell.height * 0.3))
                onDone: command.submit()
                onDismissed: commands.keyboardOpen = false
            }
        }
    }
    Component {
        id: browserPage
        WaylandHost { host: shell; compositor: shell.waylandHost }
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
            readonly property bool compact: height < 360
            readonly property var selection: browser.currentIndex >= 0 ? shell.inventory.entries[browser.currentIndex] : null
            readonly property bool selectedApk: !!selection && !selection.directory && selection.name.toLowerCase().endsWith(".apk")
            spacing: compact && keyboard.active ? 0 : 6
            function formatSize(bytes: real): string {
                if (bytes >= 1048576) return (bytes / 1048576).toFixed(1) + " MiB"
                if (bytes >= 1024) return (bytes / 1024).toFixed(1) + " KiB"
                return bytes + " byte"
            }
            function closeKeyboard(): void {
                filter.stop()
                if (!adding) shell.inventory.setSearch(search.text)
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
                id: fileToolbar
                Layout.fillWidth: true
                visible: !filePage.compact || !keyboard.active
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
                        filter.stop()
                        if (!filePage.adding) shell.inventory.setSearch(search.text)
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
                    background: GlassSurface {
                        host: shell
                        light: !shell.dark
                        tintStrength: 0.78
                        radius: 14
                        highlighted: search.activeFocus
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
                    Keys.onEscapePressed: event => {
                        event.accepted = keyboard.active
                        if (keyboard.active) filePage.closeKeyboard()
                    }
                }
                Choice {
                    text: filePage.adding ? "Buat" : "×"
                    focusPolicy: Qt.NoFocus
                    Accessible.name: filePage.adding ? "Buat folder" : "Hapus pencarian"
                    objectName: filePage.adding ? "createFolder" : "clearFilesSearch"
                    Layout.preferredHeight: 46
                    visible: filePage.adding || search.text.length > 0
                    enabled: search.text.trim().length > 0
                    Layout.preferredWidth: filePage.adding ? 62 : 46
                    onClicked: {
                        if (filePage.adding) filePage.saveFolder()
                        else { search.clear(); search.forceActiveFocus() }
                    }
                }
            }
            Timer {
                id: filter
                interval: 160
                onTriggered: if (!filePage.adding) shell.inventory.setSearch(search.text)
            }
            Copy {
                objectName: "folderError"
                Layout.fillWidth: true
                text: filePage.folderError
                visible: text.length > 0
                color: shell.muted
                font.pixelSize: filePage.compact && keyboard.active ? 12 : shell.font.pixelSize
                maximumLineCount: filePage.compact && keyboard.active ? 1 : 3
                elide: Text.ElideRight
            }
            ListView {
                id: browser
                onMovingChanged: if (shell.frameTiming) shell.frameTiming.scrolling(browser, moving)
                objectName: "browser"
                cacheBuffer: 0
                reuseItems: true
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !filePage.adding && !filePage.confirming && !(keyboard.active && filePage.compact)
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
            Item { Layout.fillHeight: true; visible: !browser.visible }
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
            Pager { visible: browser.visible && !keyboard.active && (shell.inventory.hasNext || shell.inventory.pageIndex > 0) }
            KeyboardPanel {
                id: keyboard
                host: shell
                field: search
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                Layout.minimumHeight: implicitHeight
                Layout.maximumHeight: implicitHeight
                panelHeight: filePage.compact ? 176 : 244
                active: false
                actionText: filePage.adding ? "Buat" : "Cari"
                onDone: {
                    if (filePage.adding) filePage.saveFolder()
                    else filePage.closeKeyboard()
                }
                onDismissed: filePage.closeKeyboard()
            }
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
