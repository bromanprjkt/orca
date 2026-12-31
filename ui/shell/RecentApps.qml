pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: recent
    required property var host
    objectName: "recentAppsPage"
    Label {
        visible: !recent.host.recents.length
        anchors.centerIn: parent
        width: parent.width - 50
        text: "Belum ada aplikasi yang dibuka."
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        color: "white"
        font.pixelSize: 18
    }
    ListView {
        id: cards
        objectName: "recentCards"
        anchors.fill: parent
        orientation: ListView.Horizontal
        spacing: -Math.round(width * 0.35)
        leftMargin: Math.round(width * 0.11)
        rightMargin: leftMargin
        clip: true
        model: recent.host.recents
        boundsBehavior: Flickable.StopAtBounds
        snapMode: ListView.SnapToItem
        maximumFlickVelocity: 1800
        flickDeceleration: 1800
        displaced: Transition {
            enabled: !recent.host.reduced
            NumberAnimation { properties: "x,y"; duration: 280; easing.type: Easing.BezierSpline; easing.bezierCurve: recent.host.motion.curve }
        }
        remove: Transition {
            enabled: !recent.host.reduced
            ParallelAnimation {
                NumberAnimation { property: "opacity"; to: 0; duration: 180 }
                NumberAnimation { property: "y"; to: -cards.height; duration: 260; easing.type: Easing.InCubic }
            }
        }
        onMovingChanged: if (recent.host.frameTiming) recent.host.frameTiming.scrolling(cards, moving)
        delegate: Button {
            id: card
            required property string modelData
            required property int index
            readonly property var preview: recent.host.previews[modelData]
            readonly property real distanceFromCenter: Math.min(1, Math.abs(x + width / 2 - cards.contentX - cards.width / 2) / width)
            objectName: "recent-" + modelData
            width: Math.round(cards.width * 0.78)
            height: Math.min(cards.height - 12, width * recent.host.height / recent.host.width + 38)
            y: Math.round((cards.height - height) / 2)
            z: Math.round((1 - distanceFromCenter) * 100)
            scale: recent.host.spatialMotion ? 1 - distanceFromCenter * 0.055 - (drag.pressed ? 0.012 : 0) : 1
            padding: 0
            Accessible.name: modelData + ". Buka kembali. Tekan Delete untuk menyembunyikan kartu."
            onActiveFocusChanged: if (activeFocus) cards.positionViewAtIndex(index, ListView.Contain)
            background: null
            contentItem: Item {
                Row {
                    x: 10
                    height: 30
                    spacing: 8
                    Image { width: 26; height: 26; source: recent.host.icon(card.modelData); sourceSize: Qt.size(52, 52) }
                    Label { text: card.modelData; color: "white"; font.pixelSize: 15; font.weight: Font.DemiBold; height: 26; verticalAlignment: Text.AlignVCenter }
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 42
                    anchors.bottomMargin: -4
                    anchors.leftMargin: -3
                    anchors.rightMargin: -3
                    radius: 33
                    color: "#35071118"
                }
                Rectangle {
                    id: snapshotSurface
                    anchors.fill: parent
                    anchors.topMargin: 38
                    radius: 30
                    color: recent.host.base
                    border.color: card.visualFocus ? "white" : "#6676878b"
                    border.width: card.visualFocus ? 3 : 1
                    Canvas {
                        id: preview
                        objectName: "recentPreview-" + card.modelData
                        anchors.fill: parent
                        anchors.margins: 1
                        property url source: card.preview?.url ?? ""
                        property url loadedSource
                        property bool ready: false
                        renderTarget: Canvas.Image
                        renderStrategy: Canvas.Immediate
                        function updateSource(): void {
                            if (!available) return
                            if (loadedSource.toString()) unloadImage(loadedSource)
                            loadedSource = source
                            ready = false
                            if (source.toString()) loadImage(source)
                            requestPaint()
                        }
                        onSourceChanged: updateSource()
                        onAvailableChanged: if (available) updateSource()
                        onImageLoaded: requestPaint()
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const context = getContext("2d")
                            context.clearRect(0, 0, width, height)
                            if (!source.toString() || !isImageLoaded(source)) { ready = false; return }
                            const r = Math.min(29, width / 2, height / 2)
                            context.save()
                            context.beginPath()
                            context.moveTo(r, 0)
                            context.lineTo(width - r, 0)
                            context.quadraticCurveTo(width, 0, width, r)
                            context.lineTo(width, height - r)
                            context.quadraticCurveTo(width, height, width - r, height)
                            context.lineTo(r, height)
                            context.quadraticCurveTo(0, height, 0, height - r)
                            context.lineTo(0, r)
                            context.quadraticCurveTo(0, 0, r, 0)
                            context.closePath()
                            context.clip()
                            const ratio = card.preview?.ratio ?? recent.host.width / recent.host.height
                            const drawWidth = Math.max(width, height * ratio)
                            const drawHeight = drawWidth / ratio
                            context.drawImage(source, (width - drawWidth) / 2, (height - drawHeight) / 2, drawWidth, drawHeight)
                            context.restore()
                            ready = true
                        }
                    }
                    Column {
                        visible: !preview.ready
                        anchors.centerIn: parent
                        width: parent.width - 32
                        spacing: 14
                        Image { anchors.horizontalCenter: parent.horizontalCenter; width: 72; height: width; source: recent.host.icon(card.modelData); sourceSize: Qt.size(144, 144) }
                        Label {
                            width: parent.width
                            text: card.modelData === "Terminal" ? "Pratinjau terminal disembunyikan" : "Buka kembali"
                            color: recent.host.muted
                            font.pixelSize: 14
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
            Keys.onReturnPressed: click()
            Keys.onDeletePressed: recent.host.forgetRecent(modelData)
            onClicked: recent.host.launch(modelData, false, snapshotSurface)
            ListView.onRemove: enabled = false
            transform: Translate { y: Math.round(drag.dy) }
            MouseArea {
                id: drag
                anchors.fill: parent
                property point start
                property real dy: 0
                Behavior on dy {
                    enabled: !drag.pressed && !recent.host.reduced
                    NumberAnimation { duration: 240; easing.type: Easing.OutBack; easing.overshoot: 0.4 }
                }
                onPressed: mouse => start = mapToItem(recent, mouse.x, mouse.y)
                onPositionChanged: mouse => {
                    const end = mapToItem(recent, mouse.x, mouse.y)
                    dy = start.y - end.y > Math.abs(end.x - start.x) ? Math.min(0, end.y - start.y) : 0
                }
                onCanceled: dy = 0
                onReleased: mouse => {
                    const end = mapToItem(recent, mouse.x, mouse.y)
                    if (start.y - end.y > 60 && start.y - end.y > Math.abs(end.x - start.x)) recent.host.forgetRecent(card.modelData)
                    else {
                        dy = 0
                        if (Math.hypot(end.x - start.x, end.y - start.y) < 9) card.click()
                    }
                }
            }
        }
    }
}
