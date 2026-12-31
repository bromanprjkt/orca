import QtQuick
import QtQuick.Controls.Basic

Item {
    id: symbol
    required property string name
    property color color: "white"
    implicitWidth: 24
    implicitHeight: 24
    Button {
        anchors.fill: parent
        enabled: false
        padding: 0
        background: null
        display: AbstractButton.IconOnly
        icon.source: "art/" + symbol.name + ".svg"
        icon.color: symbol.color
        icon.width: Math.min(symbol.width, symbol.height)
        icon.height: Math.min(symbol.width, symbol.height)
        Accessible.ignored: true
    }
}
