import QtQuick
import EchoPlay

// The clip is over and "Stop" holds its last frame: play it again, or go to the folder's clip before or after it.
Item {
    id: end
    TextSize.part: "bar"

    required property var ui
    property real areaTop: 0      // the free part of the window, between the title bar and the control bar
    property real areaBottom: height

    objectName: "endScreen"
    opacity: 0
    Component.onCompleted: opacity = 1
    Behavior on opacity { NumberAnimation { duration: Theme.tokens.motion.base; easing.type: Easing.OutCubic } }

    component Round: GlassPanel {
        id: round
        property alias icon: button.icon
        property alias iconSize: button.iconSize
        property alias tip: button.tip
        property alias name: button.objectName
        signal clicked()
        anchors.verticalCenter: parent.verticalCenter
        backdrop: end.ui.backdrop
        width: 40
        height: width
        radius: width / 2
        shadow: false
        fillOpacity: Theme.barOpacity
        IconButton {
            id: button
            anchors.fill: parent
            filled: true
            iconSize: 22
            onClicked: round.clicked()
        }
    }

    Rectangle { // no longer a frozen picture. Clicks go through to the video, which plays again
        anchors.fill: parent
        color: Theme.tokens.glass.overlayScrim
    }
    Item { // Play again stays in the middle whichever neighbor is missing
        anchors.horizontalCenter: parent.horizontalCenter
        y: (end.areaTop + end.areaBottom - height) / 2
        width: 56
        height: 56
        Round {
            name: "endPrevious"
            visible: end.ui.window.playlistIndex > 0
            x: -width - 16
            icon: "skip_previous"
            tip: I18n.strings.action_previous
            onClicked: end.ui.mpv.command(["playlist-prev"])
        }
        Round {
            name: "endReplay"
            width: 56
            icon: "replay"
            iconSize: 30
            tip: I18n.strings.play_again
            onClicked: end.ui.window.playAgain()
        }
        Round {
            name: "endNext"
            visible: end.ui.window.playlistIndex >= 0 && end.ui.window.playlistIndex < end.ui.window.playlist.length - 1
            x: parent.width + 16
            icon: "skip_next"
            tip: I18n.strings.action_next
            onClicked: end.ui.mpv.command(["playlist-next"])
        }
    }
}
