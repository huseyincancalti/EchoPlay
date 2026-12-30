import QtQuick
import EchoPlay

// No sound, why, and the way out: said over the chip while the chrome is up, not over the picture all the time.
Popover {
    id: card
    TextSize.part: "notices"

    required property var ui
    required property string title
    required property string body
    required property string way
    signal taken()
    readonly property var glass: Theme.tokens.glass

    backdrop: ui.backdrop
    width: Math.round(320 * TextSize.scale)
    implicitHeight: column.height + 32

    Column {
        id: column
        x: 16
        y: 16
        width: parent.width - 32
        Row {
            spacing: 10
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "volume_off"
                filled: true
                size: 22
                color: card.glass.warning
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: card.title
                color: card.glass.text
                textSize: Theme.tokens.type.label
                font.weight: Font.Bold
            }
        }
        Label {
            width: parent.width
            leftPadding: 32
            topPadding: 4
            wrapMode: Text.WordWrap
            text: card.body
            color: card.glass.textMuted
            textSize: Theme.tokens.type.small
        }
        Item { width: 1; height: 12 }
        TextButton {
            x: 32
            objectName: "soundWayOut"
            text: card.way
            onClicked: card.taken()
        }
    }
}
