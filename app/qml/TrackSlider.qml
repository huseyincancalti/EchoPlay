import QtQuick
import EchoPlay

// A slider with a knob, for values from `from` to `to`. An optional mark (mixer gain: 100%). `moved` while
// dragging, `released` at the end.
Item {
    id: slider

    property real from: 0
    property real to: 1
    property real value: 0
    property real stepSize: 0
    property real mark: NaN
    property real origin: from // where the fill starts
    property string name
    property color fill: Theme.accent
    property color track: Theme.tokens.glass.trackSoft
    property color markColor: Theme.tokens.glass.mark
    property int knobSize: 16
    readonly property bool dragging: mouse.pressed
    signal moved(real value)
    signal released()

    implicitWidth: 200
    implicitHeight: 28
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: name

    readonly property real fraction: to > from ? Math.min(1, Math.max(0, (value - from) / (to - from))) : 0

    function step(direction) {
        const delta = stepSize > 0 ? stepSize : (to - from) / 20
        moved(Math.min(to, Math.max(from, value + direction * delta)))
        released()
    }
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    Rectangle {
        id: bar
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 4
        radius: 2
        color: slider.track
        border.width: Theme.glassClear ? 1 : 0
        border.color: "#80000000"
    }
    Rectangle {
        visible: !isNaN(slider.mark)
        anchors.verticalCenter: parent.verticalCenter
        x: slider.width * (slider.mark - slider.from) / (slider.to - slider.from) - 1
        width: 2
        height: 12
        radius: 1
        color: slider.markColor
    }
    Rectangle { // from the origin to the value: from either side of 0 for a -100..100 slider
        readonly property real start: slider.to > slider.from ? Math.min(1, Math.max(0, (slider.origin - slider.from) / (slider.to - slider.from))) : 0
        anchors.verticalCenter: parent.verticalCenter
        x: slider.width * Math.min(start, slider.fraction)
        width: slider.width * Math.abs(slider.fraction - start)
        height: 4
        radius: 2
        color: slider.fill
    }
    FocusRing { target: slider; targetRadius: 8 }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: slider.width * slider.fraction - width / 2
        width: slider.knobSize
        height: width
        radius: width / 2
        color: "#FFFFFF"
        border.width: Theme.glassClear ? 1 : 0
        border.color: "#80000000"
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        anchors.leftMargin: -slider.knobSize / 2
        anchors.rightMargin: -slider.knobSize / 2
        preventStealing: true
        function apply() {
            const f = Math.min(1, Math.max(0, (mouseX - slider.knobSize / 2) / slider.width))
            let v = slider.from + f * (slider.to - slider.from)
            if (slider.stepSize > 0) v = Math.round(v / slider.stepSize) * slider.stepSize
            slider.moved(v)
        }
        onPressed: apply()
        onPositionChanged: if (pressed) apply()
        onReleased: slider.released()
    }
}
