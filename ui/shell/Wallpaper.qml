import QtQuick

Image {
    property bool soft: false
    property bool active: true
    source: active ? "art/shore.svg" : ""
    sourceSize: soft ? Qt.size(24, 52) : Qt.size(Math.ceil(width), Math.ceil(height))
    fillMode: Image.PreserveAspectCrop
    smooth: true
    cache: true
    Rectangle { anchors.fill: parent; color: parent.soft ? "#54212425" : "#16000000" }
}
