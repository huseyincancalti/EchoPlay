import QtQuick
import EchoPlay

// One of two ways to save the clips, with a small drawing of what comes out: `bars` are its pieces, side by side or stacked.
Item {
    id: choice

    property string title
    property string note
    property bool chosen: false
    property int bars: 1
    property bool stacked: false // sounds one under the other, instead of videos side by side
    property bool seams: false   // one video made of several
    signal clicked()

    implicitHeight: Math.max(64, words.height + 20)
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: title + ". " + note
    Accessible.checked: chosen
    Keys.onReturnPressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: 11
        color: choice.chosen ? Qt.alpha(Theme.tokens.glass.text, 0.14) : Theme.tokens.glass.control
        border.width: choice.chosen ? 2 : 0
        border.color: "#FFFFFF"
    }
    Rectangle { anchors.fill: parent; radius: 11; color: Theme.tokens.glass.controlSubtle; opacity: mouse.containsMouse ? 1 : 0 }
    FocusRing { target: choice; targetRadius: 11 }
    Item {
        id: drawing
        x: 14
        width: 46
        height: 30
        anchors.verticalCenter: parent.verticalCenter
        opacity: choice.chosen ? 1 : 0.45
        Repeater {
            model: Math.min(4, choice.bars)
            Rectangle {
                required property int index
                readonly property int count: Math.min(4, choice.bars)
                readonly property real thick: choice.stacked ? Math.min(12, (30 - (count - 1) * 3) / count) : 20
                x: choice.stacked ? 0 : index * (46 + 4) / count
                y: choice.stacked ? 15 - (count * thick + (count - 1) * 3) / 2 + index * (thick + 3) : 5
                width: choice.stacked ? 46 : (46 + 4) / count - 4
                height: thick
                radius: 3
                color: !choice.stacked ? Theme.accent : count === 1 ? "#C9BDB6" : ["#FFB27A", "#7CC7FF", "#B9E08A", "#E3A6FF"][index]
            }
        }
        Rectangle { visible: choice.seams; x: 22; y: 5; width: 2; height: 20; color: Theme.tokens.glass.fill }
    }
    Column {
        id: words
        anchors.left: drawing.right
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: choice.chosen ? 42 : 12
        anchors.verticalCenter: parent.verticalCenter
        Label { width: parent.width; wrapMode: Text.WordWrap; text: choice.title; color: Theme.tokens.glass.text; font.weight: Font.Bold; font.pixelSize: Theme.tokens.type.label }
        Label { width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 5; text: choice.note; color: Theme.tokens.glass.textMuted; font.pixelSize: Theme.tokens.type.small }
    }
    Rectangle {
        visible: choice.chosen
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 22
        height: 22
        radius: 11
        color: "#FFFFFF"
        Icon { anchors.centerIn: parent; name: "check"; size: 16; color: "#111111" }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: choice.clicked() }
}
