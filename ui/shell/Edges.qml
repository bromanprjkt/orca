pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: edges
    required property var host
    property real lift: 0
    property real slide: 0
    property real pull: 0
    property bool pulling: false
    readonly property bool dragging: bar.pressed || leftEdge.pressed || pulling
    readonly property bool returning: settleLift.running || settleSlide.running
    readonly property int threshold: Math.round(Math.min(76, height * 0.14))
    Behavior on lift {
        enabled: !bar.pressed && !edges.host.reduced
        NumberAnimation { id: settleLift; duration: 280; easing.type: Easing.BezierSpline; easing.bezierCurve: edges.host.motion.curve }
    }
    Behavior on slide {
        enabled: !bar.pressed && !leftEdge.pressed && !edges.host.reduced
        NumberAnimation { id: settleSlide; duration: 280; easing.type: Easing.BezierSpline; easing.bezierCurve: edges.host.motion.curve }
    }

    // Only claim the edges. The middle of the screen stays available to lists and text fields.
    MouseArea {
        id: leftEdge
        enabled: !!edges.host.page && !edges.host.panel && !edges.host.nativeApplication
        width: 14
        anchors.top: parent.top
        anchors.topMargin: 60
        anchors.bottom: bar.top
        property point start
        onPressed: mouse => start = Qt.point(mouse.x, mouse.y)
        onPositionChanged: mouse => {
            const dx = mouse.x - start.x
            edges.slide = dx > Math.abs(mouse.y - start.y) ? Math.min(dx, width * 15) : 0
        }
        onReleased: mouse => {
            const dx = mouse.x - start.x
            if (dx > edges.width * 0.23 && dx > Math.abs(mouse.y - start.y)) edges.host.back("right")
            edges.slide = 0
        }
        onCanceled: edges.slide = 0
    }
    StatusStrip {
        host: edges.host
        anchors.top: parent.top
        width: parent.width
    }
    MouseArea {
        width: parent.width
        height: 48
        property point start
        property string targetPanel
        onPressed: mouse => {
            start = Qt.point(mouse.x, mouse.y)
            targetPanel = mouse.x >= width * 0.58 ? "controls" : "notifications"
        }
        onPositionChanged: mouse => {
            if (edges.host.panel) return
            const dy = Math.max(0, mouse.y - start.y)
            if (dy > 8 && dy > Math.abs(mouse.x - start.x)) {
                edges.pulling = true
                edges.host.shownPanel = targetPanel
            }
            if (edges.pulling) edges.pull = Math.min(1, dy / (edges.height * 0.58))
        }
        onReleased: mouse => {
            edges.pulling = false
            const dy = mouse.y - start.y
            const dx = mouse.x - start.x
            if (Math.hypot(dy, dx) < 8 && edges.host.panel === targetPanel) edges.host.closePanel()
            else if ((dy > edges.threshold && dy > Math.abs(dx)) || Math.hypot(dy, dx) < 8)
                edges.host.openPanel(targetPanel)
            edges.pull = 0
        }
        onCanceled: { edges.pulling = false; edges.pull = 0 }
    }
    Timer {
        id: hold
        interval: 270
        onTriggered: bar.paused = true
    }
    MouseArea {
        id: bar
        anchors.bottom: parent.bottom
        width: parent.width
        height: 34
        property point start
        property point anchor
        property bool paused: false
        property double stillSince: 0
        function reset(): void {
            hold.stop()
            paused = false
            stillSince = 0
            edges.lift = 0
            edges.slide = 0
        }
        onPressed: mouse => {
            reset()
            start = Qt.point(mouse.x, mouse.y)
            anchor = start
        }
        onPositionChanged: mouse => {
            const dx = mouse.x - start.x
            const dy = start.y - mouse.y
            const vertical = dy > Math.abs(dx)
            if (vertical && dy > edges.threshold && !edges.host.panel) {
                if (Math.hypot(mouse.x - anchor.x, mouse.y - anchor.y) > 10) {
                    anchor = Qt.point(mouse.x, mouse.y)
                    paused = false
                    stillSince = Date.now()
                    hold.restart()
                }
            } else {
                hold.stop()
                paused = false
                stillSince = 0
                anchor = start
            }
            edges.lift = vertical ? Math.min(dy, edges.height * 0.46) : 0
            edges.slide = !edges.host.panel && !vertical && edges.host.recents.length > 1
                          ? Math.max(-150, Math.min(150, dx * 0.7)) : 0
        }
        onReleased: mouse => {
            const dx = mouse.x - start.x
            const dy = start.y - mouse.y
            if (dy > edges.threshold && dy > Math.abs(dx)) {
                // The animation timer may still be waiting for a frame when the finger lifts.
                const held = paused || (stillSince > 0 && Date.now() - stillSince >= hold.interval)
                if (edges.host.panel) edges.host.closePanel()
                else if (held || !edges.host.page) edges.host.openPanel("recent")
                else edges.host.goHome("top")
            } else if (!edges.host.panel && Math.abs(dx) > edges.width * 0.21 && Math.abs(dx) > Math.abs(dy)) {
                edges.host.quickSwitch(dx > 0 ? 1 : -1)
            } else if (Math.hypot(dx, dy) < 8) {
                if (edges.host.panel) edges.host.closePanel()
                else if (edges.host.page) edges.host.goHome()
                else edges.host.openPanel("recent")
            }
            reset()
        }
        onCanceled: reset()
        Rectangle {
            width: bar.paused ? 97 : 125
            height: 5
            radius: 3
            y: 17
            anchors.horizontalCenter: parent.horizontalCenter
            color: bar.paused ? "#48cfff" : edges.host.page && !edges.host.panel ? edges.host.ink : "white"
        }
    }
}
