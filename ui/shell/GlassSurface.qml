pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: glass
    required property var host
    property bool pressed: false
    property bool selected: false
    property bool highlighted: false
    property bool light: false
    property bool edgeLighting: true
    property color baseTint: light ? "#e8f0f7" : "#132128"
    property real tintStrength: 0.48
    property real motionOffset: 0
    readonly property bool clearGlass: !host.opaque
    readonly property bool hardwareGlass: clearGlass && host.foreground
        && GraphicsInfo.api !== GraphicsInfo.Software && GraphicsInfo.api !== GraphicsInfo.Unknown
    readonly property ShaderEffect activeEffect: optics.item as ShaderEffect
    // Qt can reuse QSB metadata without updating a new instance's Compiled status.
    readonly property bool shaderReady: !!activeEffect && activeEffect.status !== ShaderEffect.Error
    readonly property string shaderLog: activeEffect?.log ?? ""
    readonly property point sceneOrigin: {
        const movement = host.cover + host.reveal + host.lift + motionOffset
        return mapToItem(host.contentItem, movement * 0, 0)
    }
    radius: Math.min(28, height / 2)
    color: selected ? "#edf2f4" : !clearGlass ? (light ? "#edf2f7" : "#26333b")
        : Qt.rgba(baseTint.r, baseTint.g, baseTint.b, pressed ? Math.min(0.9, tintStrength + 0.15) : tintStrength)
    border.width: !edgeLighting ? 0 : highlighted ? 2 : 1
    border.color: highlighted ? "white" : !clearGlass ? "#34566369" : "#66e1f3f8"
    antialiasing: true
    scale: host.spatialMotion && pressed ? 0.975 : 1
    Behavior on scale {
        enabled: !glass.host.reduced
        NumberAnimation { duration: glass.pressed ? 90 : 240; easing.type: Easing.OutBack; easing.overshoot: 0.4 }
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: -2
        radius: glass.radius + 2
        color: "#17020a0e"
        visible: glass.clearGlass && glass.edgeLighting
        z: -1
    }
    Loader {
        id: optics
        anchors.fill: parent
        active: glass.hardwareGlass && glass.visible && width > 0 && height > 0
        sourceComponent: ShaderEffect {
            property vector2d surfaceSize: Qt.vector2d(glass.width, glass.height)
            property vector2d surfaceOrigin: Qt.vector2d(glass.sceneOrigin.x, glass.sceneOrigin.y)
            property vector2d viewportSize: Qt.vector2d(glass.host.width, glass.host.height)
            property real cornerRadius: glass.radius
            property real pressedAmount: glass.pressed ? 1 : 0
            property real selectedAmount: glass.selected ? 1 : 0
            property real tintAmount: glass.tintStrength
            property color materialTint: glass.baseTint
            property real edgeStrength: glass.edgeLighting ? 1 : 0
            property var wallpaper: texture
            fragmentShader: "shaders/glass.frag.qsb"
            blending: true
            Image {
                id: texture
                visible: false
                source: "art/shore.svg"
                sourceSize: Qt.size(390, 844)
                smooth: true
                cache: true
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: Math.max(0, glass.radius - 1)
        visible: glass.clearGlass && !glass.shaderReady
        gradient: Gradient {
            GradientStop { position: 0; color: glass.pressed ? "#49ffffff" : "#30ffffff" }
            GradientStop { position: 0.38; color: "#06ffffff" }
            GradientStop { position: 0.7; color: "#04031116" }
            GradientStop { position: 1; color: "#1dcae7ef" }
        }
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: Math.max(0, glass.radius - 2)
        color: "transparent"
        border.width: 1
        border.color: "#14e2f7ff"
        visible: glass.clearGlass && glass.edgeLighting && !glass.selected
    }
    Rectangle {
        width: Math.max(0, parent.width - Math.min(glass.radius, 16) * 2)
        height: 1
        anchors.horizontalCenter: parent.horizontalCenter
        y: 1
        color: "#65f0fbff"
        visible: glass.clearGlass && glass.edgeLighting && glass.width > glass.height * 1.5
    }
}
