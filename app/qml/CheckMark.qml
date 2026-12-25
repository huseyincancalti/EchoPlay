import QtQuick
import EchoPlay

// A check box's box.
Rectangle {
    property bool on: false
    width: 20
    height: 20
    radius: 6
    color: on ? "#FFFFFF" : "transparent"
    border.width: on ? 0 : 2
    border.color: Theme.tokens.glass.textMuted
    Icon { visible: parent.on; anchors.centerIn: parent; name: "check"; size: 16; color: "#111111" }
}
