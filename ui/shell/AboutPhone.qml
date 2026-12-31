pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Flickable {
    id: about
    onMovingChanged: if (about.host.frameTiming) about.host.frameTiming.scrolling(about, moving)
    required property var host
    readonly property var info: host.systemInfo
    readonly property var graphics: host.graphicsInfo
    readonly property var timing: host.frameTiming ? host.frameTiming.summary : ({samples: 0})
    objectName: "aboutPage"
    contentWidth: width
    contentHeight: content.height + 14
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    ScrollBar.vertical: ScrollBar {}

    component Detail: Column {
        id: row
        required property string label
        required property string field
        width: fields.width
        spacing: 3
        topPadding: 10
        Label {
            x: 16; text: row.label
            color: about.host.muted; font.pixelSize: 13; font.weight: Font.Medium
        }
        Label {
            objectName: "info-" + row.field
            x: 16; width: parent.width - 32
            color: about.host.ink; font.pixelSize: about.host.font.pixelSize
            text: about.info[row.field] || "Tidak tersedia"
            wrapMode: Text.Wrap; textFormat: Text.PlainText
            bottomPadding: 8
        }
        Rectangle { x: 16; width: row.width - 32; height: 1; color: about.host.muted; opacity: 0.15 }
    }
    Column {
        id: content
        width: about.width
        spacing: 12
        GlassSurface {
            host: about.host; light: !about.host.dark; tintStrength: 0.72; motionOffset: about.contentY
            width: parent.width; height: identity.height + 32; radius: 14
            Column {
                id: identity
                x: 18; y: 16; width: parent.width - 36; spacing: 6
                Row {
                    spacing: 10
                    UiSymbol { name: "fin"; color: about.host.accent; width: 40; height: 32 }
                    Label { text: "ORCA"; color: about.host.ink; font.pixelSize: 27; font.bold: true }
                }
                Label {
                    objectName: "info-version"
                    text: about.info.version ? "Versi ORCA\n" + about.info.version : "Pratinjau shell"
                    textFormat: Text.PlainText; wrapMode: Text.Wrap; width: parent.width
                    color: about.host.muted; font.pixelSize: about.width < 300 ? 12 : 13
                }
            }
        }
        GlassSurface {
            host: about.host; light: !about.host.dark; tintStrength: 0.72; motionOffset: about.contentY
            width: parent.width; height: fields.height + 5; radius: 14
            Column {
                id: fields
                width: parent.width
                Detail { label: "Model perangkat"; field: "model" }
                Detail { label: "Nama board"; field: "board" }
                Detail { label: "Kernel"; field: "kernel" }
                Detail { label: "Arsitektur"; field: "arch" }
                Detail { label: "SoC"; field: "soc"; visible: !!about.info.soc }
                Detail { label: "Sistem dasar"; field: "os" }
                Detail { label: "Build shell"; field: "build" }
                Detail { label: "Versi Qt"; field: "qt" }
                Detail { label: "CPU aktif (indeks)"; field: "cpuOnline" }
                Detail { label: "CPU tersedia (indeks)"; field: "cpuPossible" }
            }
        }
        Label {
            text: "Rendering antarmuka"; color: about.host.ink
            font.pixelSize: about.host.font.pixelSize; font.bold: true
        }
        Label {
            objectName: "renderingDetails"
            width: parent.width; padding: 14
            text: (about.graphics.api === "software" ? "Software (CPU)"
                  : about.graphics.api === "unknown" ? "API rendering belum tersedia" : about.graphics.api)
                  + "\n" + about.graphics.message
                  + (about.graphics.renderer ? "\nRenderer: " + about.graphics.renderer : "")
                  + (about.graphics.vendor ? "\nVendor: " + about.graphics.vendor : "")
                  + (about.graphics.version ? "\nVersi API: " + about.graphics.version : "")
                  + (about.graphics.platform ? "\nPlatform Qt: " + about.graphics.platform : "")
                  + (about.graphics.presentation ? "\nPresentasi: " + about.graphics.presentation : "")
                  + (about.timing.samples > 0
                     ? "\nInterval frame Qt, " + about.timing.samples + " sampel"
                       + "\nMedian " + about.timing.medianMs.toFixed(1) + " ms"
                       + " · P95 " + about.timing.p95Ms.toFixed(1) + " ms"
                       + "\nDi atas 16,67 ms · " + about.timing.overBudget + " interval"
                     : "\nBelum ada sampel gerakan.")
                  + (about.timing.renderSamples > 0
                     ? "\nWaktu render Qt, median " + about.timing.renderMedianMs.toFixed(1)
                       + " ms · P95 " + about.timing.renderP95Ms.toFixed(1) + " ms" : "")
                  + (about.timing.processCpuPercent !== undefined
                     ? "\nCPU proses saat gerakan · " + about.timing.processCpuPercent.toFixed(0) + "%" : "")
            textFormat: Text.PlainText; wrapMode: Text.Wrap
            color: about.host.ink; font.pixelSize: 14
            background: GlassSurface { host: about.host; light: !about.host.dark; tintStrength: 0.72; radius: 16;  }
        }
        Label {
            visible: !!about.info.bootLog
            text: "Log boot sesi ini"; color: about.host.ink
            font.pixelSize: about.host.font.pixelSize; font.bold: true
        }
        Label {
            objectName: "deviceDiagnostics"; visible: !!text
            width: parent.width; padding: 14
            text: about.info.debugStatus || ""
            color: about.host.ink; font.pixelSize: 14
            textFormat: Text.PlainText; wrapMode: Text.Wrap
            background: GlassSurface { host: about.host; light: !about.host.dark; tintStrength: 0.72; radius: 16;  }
        }
        Label {
            objectName: "bootHistory"; visible: !!text
            width: parent.width; padding: 14
            text: about.info.bootLog; color: about.host.ink; font.pixelSize: 14
            textFormat: Text.PlainText; wrapMode: Text.Wrap
            background: GlassSurface { host: about.host; light: !about.host.dark; tintStrength: 0.72; radius: 16;  }
        }
    }
}
