import QtQuick
import EchoPlay

// What the clips are for, one of three: `main` is the big one most people want, the others stay small beneath it.
Item {
    id: card

    property string icon
    property string title
    property string note
    property bool main: false
    property bool chosen: false
    signal clicked()
    readonly property var glass: Theme.tokens.glass

    implicitHeight: words.height + (main ? 30 : 20)
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: title
    Accessible.checked: chosen
    Keys.onReturnPressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: 14
        color: card.chosen ? Qt.tint(card.glass.fill, Qt.alpha(Theme.accent, 0.2)) : Qt.alpha(card.glass.text, mouse.containsMouse ? 0.12 : card.main ? 0.08 : 0.04)
        border.width: card.chosen ? 2 : 1
        border.color: card.chosen ? Theme.accent : card.glass.border
    }
    FocusRing { target: card; targetRadius: 14 }
    Icon {
        id: sign
        x: card.main ? 18 : 12
        anchors.verticalCenter: parent.verticalCenter
        name: card.icon
        size: card.main ? 30 : 20
        color: card.chosen ? Theme.accent : card.glass.textMuted
    }
    Column {
        id: words
        anchors.left: sign.right
        anchors.leftMargin: card.main ? 16 : 10
        anchors.right: parent.right
        anchors.rightMargin: card.main ? 52 : 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Label { width: parent.width; wrapMode: Text.WordWrap; text: card.title; color: card.chosen || card.main ? card.glass.text : card.glass.textMuted; textSize: card.main ? Theme.tokens.type.title : Theme.tokens.type.body; font.weight: Font.Bold }
        Label { width: parent.width; wrapMode: Text.WordWrap; text: card.note; color: card.glass.textMuted; textSize: Theme.tokens.type.small }
    }
    Icon { visible: card.main && card.chosen; anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; name: "check_circle"; filled: true; size: 24; color: Theme.accent }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: card.clicked() }
}
