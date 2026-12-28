import QtQuick
import EchoPlay

// "Clean" for one sound (Mixer::Cleaning): in the mixer beside its volume, and the same in the clips' save screen.
TextButton {
    id: chip

    property bool on
    property string name // the sound's

    implicitHeight: 28
    padding: 10
    fontSize: Theme.tokens.type.small
    style: on ? "primary" : "control"
    text: I18n.strings.clean
    Accessible.role: Accessible.CheckBox
    Accessible.name: name + ", " + text
    Accessible.checked: on
    HoverTip { anchors.fill: parent; text: I18n.strings.clean_tip }
}
