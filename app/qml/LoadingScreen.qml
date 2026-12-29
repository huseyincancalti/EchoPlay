import QtQuick
import EchoPlay

// The window's first picture: it is on screen before the fonts, mpv's renderer and the file are ready. No text here:
// one Text item makes Qt read every installed font first (Theme.fontsReady).
Rectangle {
    id: loading

    required property WindowChrome chrome
    required property var window
    property bool covered: false // the start screen lies over it: turning unseen, the ring drew 144 pictures a second for nobody
    readonly property int ringWidth: 3
    readonly property bool titled: !!titleBar.item

    objectName: "loadingScreen"

    Image {
        anchors.centerIn: parent
        width: 40
        height: 40
        source: "qrc:/images/logo.png"
        sourceSize: Qt.size(80, 80)
        smooth: true
    }
    Rectangle {
        anchors.fill: spinner
        radius: width / 2
        color: "transparent"
        border.width: loading.ringWidth
        border.color: Qt.alpha(Theme.accent, 0.2)
    }
    Item { // a quarter of the ring, going round
        id: spinner
        anchors.centerIn: parent
        width: 84
        height: 84
        Item {
            width: parent.width / 2
            height: parent.height / 2
            clip: true
            Rectangle {
                width: spinner.width
                height: spinner.height
                radius: width / 2
                color: "transparent"
                border.width: loading.ringWidth
                border.color: Theme.accent
                antialiasing: true
            }
        }
        RotationAnimator on rotation { // on the render thread: it turns while the GUI thread is busy
            running: loading.visible && !loading.covered
            from: 0
            to: 360
            duration: 900
            loops: Animation.Infinite
        }
    }
    // Only a slow file (a sleeping disk, a network folder) gets the title bar: its name, and a way to close.
    Timer {
        id: slow
        property bool passed: false
        running: loading.visible
        interval: 1000
        onTriggered: passed = true
        onRunningChanged: if (running) passed = false
    }
    Loader {
        id: titleBar
        width: parent.width
        active: slow.passed && loading.visible && Theme.fontsReady
        onActiveChanged: if (active) setSource("TitleBar.qml", {
            title: loading.window.file.split(/[\\/]/).pop() || "EchoPlay", chrome: loading.chrome, window: loading.window})
    }
}
