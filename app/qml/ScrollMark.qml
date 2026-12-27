import QtQuick
import EchoPlay

// Where a list is and that it goes on: a thin bar at the right edge of a Flickable, which can be dragged. Only when there is
// more than fits.
Item {
    id: mark

    required property Flickable list
    property color color: Theme.tokens.glass.text

    visible: list.contentHeight > list.height + 1
    parent: list.parent
    x: list.x + list.width + 6
    y: list.y
    width: 12
    height: list.height
    Rectangle {
        id: thumb
        readonly property real room: mark.height - height
        x: 3
        y: room * Math.min(1, Math.max(0, mark.list.contentY / Math.max(1, mark.list.contentHeight - mark.list.height)))
        width: 5
        height: Math.max(36, mark.height * mark.list.height / Math.max(1, mark.list.contentHeight))
        radius: 2.5
        color: Qt.alpha(mark.color, mouse.pressed ? 0.55 : mouse.containsMouse ? 0.42 : 0.26)
    }
    MouseArea {
        id: mouse
        property real grip // where on the thumb it is held
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        function put() { mark.list.contentY = Math.min(1, Math.max(0, (mouseY - grip) / Math.max(1, thumb.room))) * (mark.list.contentHeight - mark.list.height) }
        onPressed: {
            grip = mouseY >= thumb.y && mouseY <= thumb.y + thumb.height ? mouseY - thumb.y : thumb.height / 2
            put()
        }
        onPositionChanged: if (pressed) put()
    }
}
