import QtQuick
import EchoPlay

// A text size: a small A, the percent, a big A. A click on the percent lists them all. Buttons, not a slider: the settings window itself grows with some of them, and a
// slider would move away under the hand.
Row {
    id: step

    required property var settings // SettingsOverlay: showList()
    property int percent: 100
    signal moved(int percent)
    function takeFocus() { more.forceActiveFocus() } // from a button beside it that goes away once pressed

    spacing: 6
    component Letter: Item {
        id: letter
        property int by
        property int size
        readonly property bool can: by < 0 ? step.percent > Theme.textSizeMin : step.percent < Theme.textSizeMax
        width: 48
        height: 40
        opacity: can ? 1 : 0.35
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: by < 0 ? I18n.strings.textsize_smaller : I18n.strings.textsize_bigger
        function go() { if (can) step.moved(step.percent + by) }
        Keys.onReturnPressed: go()
        Keys.onSpacePressed: go()
        Rectangle { anchors.fill: parent; radius: 10; color: mouse.containsMouse && letter.can ? Theme.colors.controlStrong : Theme.colors.control }
        FocusRing { target: letter; targetRadius: 10 }
        Label { anchors.centerIn: parent; text: "A" + (letter.by < 0 ? "\u2212" : "+"); color: Theme.colors.text; textSize: letter.size; font.weight: Font.Bold }
        MouseArea { // held down it goes on by itself
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onPressed: { letter.go(); again.interval = 450; again.start() }
            onReleased: again.stop()
            onCanceled: again.stop()
        }
        Timer { id: again; repeat: true; onTriggered: { interval = 130; letter.go() } }
    }
    Letter { objectName: step.objectName + "Less"; by: -5; size: 13 }
    Item {
        id: value
        objectName: step.objectName + "Pick"
        width: 92
        height: 40
        activeFocusOnTab: true
        Accessible.role: Accessible.ComboBox
        Accessible.name: I18n.strings.textsize_title + " " + step.percent + "%"
        Keys.onReturnPressed: pick()
        Keys.onSpacePressed: pick()
        function pick() {
            const all = []
            for (let p = Theme.textSizeMin; p <= Theme.textSizeMax; p += 5) all.push({value: p, label: p + "%"})
            step.settings.showList(value, all, step.percent, percent => step.moved(percent))
        }
        Rectangle { anchors.fill: parent; radius: 10; color: Theme.colors.control; opacity: pickMouse.containsMouse ? 1 : 0.5 }
        FocusRing { target: value; targetRadius: 10 }
        Row {
            anchors.centerIn: parent
            spacing: 4
            Label { anchors.verticalCenter: parent.verticalCenter; text: step.percent + "%"; color: Theme.colors.text; textSize: Theme.tokens.type.label; font.weight: Font.Bold; font.features: {"tnum": 1} }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "expand_more"; size: 18; color: Theme.colors.textMuted }
        }
        MouseArea { id: pickMouse; anchors.fill: parent; hoverEnabled: true; onClicked: value.pick() }
    }
    Letter { id: more; objectName: step.objectName + "More"; by: 5; size: 19 }
}
