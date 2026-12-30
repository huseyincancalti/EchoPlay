import QtQuick
import EchoPlay

// The window's buttons from its first picture on, until a screen with a title bar of its own is there: that one waits for
// the fonts (up to seconds, Theme::readSystemFonts), and the clip plays before it. Drawn, no text: see LoadingScreen.
Rectangle {
    id: bar

    required property WindowChrome chrome
    required property var window
    property color foreground

    height: chrome.captionHeight

    component CaptionButton: Item {
        property bool hot: mouse.containsMouse
        property color hotColor: Qt.alpha(bar.foreground, 0.10)
        property alias enabledMouse: mouse.enabled
        signal clicked()
        width: bar.chrome.buttonWidth
        height: bar.height
        Rectangle {
            anchors.fill: parent
            color: parent.hot ? parent.hotColor : "transparent"
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
    component Line: Rectangle {
        anchors.centerIn: parent
        width: 12
        height: 1.5
        color: bar.foreground
        antialiasing: true
    }
    Row {
        anchors.right: parent.right
        CaptionButton {
            objectName: "earlyMinimize"
            onClicked: bar.chrome.minimize()
            Line {}
        }
        CaptionButton { // Windows owns this one's input, as in TitleBar
            hot: bar.chrome.maximizeHovered
            enabledMouse: false
            Rectangle {
                anchors.centerIn: parent
                width: 11
                height: 11
                color: "transparent"
                border.width: 1.5
                border.color: bar.foreground
            }
        }
        CaptionButton {
            objectName: "earlyClose"
            hotColor: "#C42B1C"
            onClicked: bar.window.close()
            Line { width: 15; rotation: 45 }
            Line { width: 15; rotation: -45 }
        }
    }
}
