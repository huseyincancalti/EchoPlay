import QtQuick
import EchoPlay

// The clip is over and "Stop" holds its last frame: play it again, loop it, or go on to the folder's next clip.
Item {
    id: end

    required property var ui
    property real areaTop: 0      // the free part of the window, between the title bar and the control bar
    property real areaBottom: height
    readonly property bool hasNext: ui.window.playlistIndex >= 0 && ui.window.playlistIndex < ui.window.playlist.length - 1

    objectName: "endScreen"
    opacity: 0
    Component.onCompleted: opacity = 1
    Behavior on opacity { NumberAnimation { duration: Theme.tokens.motion.base; easing.type: Easing.OutCubic } }

    Rectangle { // no longer a frozen picture. Clicks go through to the video, which plays again
        anchors.fill: parent
        color: Theme.tokens.glass.overlayScrim
    }
    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: (end.areaTop + end.areaBottom - height) / 2
        spacing: Theme.tokens.space.lg
        GlassPanel {
            anchors.horizontalCenter: parent.horizontalCenter
            backdrop: end.ui.backdrop
            width: 96
            height: 96
            radius: width / 2
            fillOpacity: Theme.barOpacity
            IconButton {
                objectName: "endReplay"
                anchors.fill: parent
                icon: "replay"
                iconSize: 52
                tip: I18n.strings.play_again
                onClicked: end.ui.window.playAgain()
            }
        }
        GlassPanel {
            anchors.horizontalCenter: parent.horizontalCenter
            backdrop: end.ui.backdrop
            width: choices.width + 8
            height: 44
            radius: height / 2
            shadow: false
            fillOpacity: Theme.barOpacity
            Row {
                id: choices
                x: 4
                anchors.verticalCenter: parent.verticalCenter
                TextButton { // the setting itself: every clip loops from now on, until it is changed in the gear's menu
                    objectName: "endLoop"
                    style: "plain"
                    radius: height / 2
                    text: I18n.strings.end_loop
                    onClicked: {
                        PlayerSettings.endMode = "loop"
                        end.ui.window.showToast(I18n.strings.end_title + ": " + I18n.strings.end_loop, 2500)
                        end.ui.window.playAgain()
                    }
                }
                TextButton {
                    objectName: "endNext"
                    visible: end.hasNext
                    style: "plain"
                    radius: height / 2
                    icon: "skip_next"
                    iconFilled: true
                    text: I18n.strings.end_next
                    onClicked: end.ui.mpv.command(["playlist-next"])
                }
            }
        }
    }
}
