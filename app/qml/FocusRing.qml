import QtQuick

// The keyboard focus mark: 2 px white with a dark line round it, 2 px outside the control. Two colors, as Windows' own: one of them
// shows on anything, an orange button on dark glass or a light window alike. A click never moves focus here (MouseArea does
// not take it), so only Tab shows it.
Rectangle {
    id: ring

    required property Item target
    property real targetRadius: 0

    visible: target.activeFocus
    anchors.fill: parent
    anchors.margins: -4
    radius: targetRadius + 4
    color: "transparent"
    border.width: 2
    border.color: "#FFFFFF"
    Rectangle {
        anchors.fill: parent
        anchors.margins: -1
        radius: ring.radius + 1
        color: "transparent"
        border.width: 1
        border.color: "#B3000000"
    }
}
