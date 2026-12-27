import QtQuick
import EchoPlay

// Settings > Appearance > Text size, part by part: a small picture of EchoPlay with its parts by name, and
// only for the chosen one its size and a sample as big as the real thing. Why: docs/design/clip-screen.md's rules, and the critique
// of 2026-12-27 (six equal sliders whose effect nobody saw).
Item {
    id: parts

    required property var settings // SettingsOverlay
    property string part: "bar"
    readonly property var strings: I18n.strings
    readonly property var colors: Theme.colors
    readonly property var glass: Theme.tokens.glass
    readonly property var sizes: Theme.textSizes
    readonly property bool narrow: width < 560 // not by the text size: the layout must not turn over while it is being changed

    function scaleOf(name) { return (sizes[name] || sizes.all) / 100 }

    height: narrow ? picture.height + 16 + chosen.height : Math.max(picture.height, chosen.height)

    // A part, where it is on the screen: its name in its own text size, the number only where it goes its own way.
    component Spot: Rectangle {
        id: spot
        property string name
        readonly property bool lit: parts.part === name
        readonly property int own: parts.sizes[name]
        objectName: "textSizePart-" + name
        color: lit ? Theme.accent : mouse.containsMouse ? "#5A565E" : "#38353B"
        radius: 7
        border.width: 1
        border.color: lit ? Theme.accent : "#66FFFFFF"
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: parts.strings["textsize_" + name]
        Accessible.description: parts.strings["textsize_where_" + name]
        Accessible.checked: lit
        Keys.onReturnPressed: parts.part = name
        Keys.onSpacePressed: parts.part = name
        Behavior on color { ColorAnimation { duration: Theme.tokens.motion.fast } }
        FocusRing { target: spot; targetRadius: spot.radius }
        Label {
            anchors.fill: parent
            anchors.margins: 4
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            maximumLineCount: Math.max(1, Math.floor(height / (font.pixelSize * 1.2)))
            text: parts.strings["textsize_" + spot.name] + (spot.own ? " " + spot.own + "%" : "")
            color: spot.lit ? Theme.onAccent : "#F4F2EF"
            font.pixelSize: Math.round(Theme.tokens.type.caption * parts.scaleOf(spot.name))
            font.weight: Font.DemiBold
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: parts.part = spot.name
        }
    }

    Item { // the player with everything open, and below it the two screens that take all of it
        id: picture
        objectName: "textSizePicture"
        width: parts.narrow ? parts.width : Math.min(340, parts.width * 0.48)
        height: 236
        Rectangle {
            width: parent.width
            height: 180
            radius: 10
            border.width: 1
            border.color: parts.colors.border
            gradient: Gradient { GradientStop { position: 0; color: "#46617A" } GradientStop { position: 1; color: "#6B5A45" } }
        }
        Spot { name: "notices"; x: parent.width * 0.05; y: 10; width: parent.width * 0.56; height: 30; radius: 15 }
        Spot { name: "menus"; x: parent.width * 0.30; y: 50; width: parent.width * 0.31; height: 80 }
        Spot { name: "playlist"; x: parent.width * 0.65; y: 10; width: parent.width * 0.30; height: 120 }
        Spot { name: "bar"; x: 10; y: 140; width: parent.width - 20; height: 32 }
        Spot { name: "cut"; y: 190; width: (parent.width - 10) / 2; height: 46 }
        Spot { name: "settings"; x: (parent.width + 10) / 2; y: 190; width: (parent.width - 10) / 2; height: 46 }
    }

    Column { // the chosen one
        id: chosen
        readonly property int own: parts.sizes[parts.part]
        x: parts.narrow ? 0 : picture.width + 24
        y: parts.narrow ? picture.height + 16 : 0
        width: parts.width - x
        spacing: 10
        Column {
            width: parent.width
            spacing: 3
            Label { width: parent.width; text: parts.strings["textsize_" + parts.part]; color: parts.colors.text; textSize: Theme.tokens.type.title; font.weight: Font.Bold }
            Label { width: parent.width; wrapMode: Text.WordWrap; text: parts.strings["textsize_where_" + parts.part]; color: parts.colors.textMuted; textSize: Theme.tokens.type.small }
        }
        Rectangle { // as big as the real thing
            objectName: "textSizeSample"
            width: parent.width
            height: 76
            radius: 12
            color: Theme.tokens.glass.fill
            border.width: 1
            border.color: parts.colors.border
            clip: true
            Item {
                id: sample
                anchors.fill: parent
                anchors.margins: 14
                TextSize.part: parts.part
                component Words: Label { anchors.verticalCenter: parent ? parent.verticalCenter : undefined; color: parts.glass.text; font.weight: Font.DemiBold }
                component Sign: Icon { anchors.verticalCenter: parent ? parent.verticalCenter : undefined; color: parts.glass.text; filled: true }
                Row {
                    visible: parts.part === "bar"
                    height: parent.height
                    spacing: 14
                    Sign { name: "play_arrow"; size: 32 }
                    Words { text: "0:48 / 2:00"; font.features: {"tnum": 1} }
                    Sign { name: "content_cut"; size: 20; filled: false }
                    Words { text: parts.strings.cut_title; font.weight: Font.Bold }
                }
                Item {
                    visible: parts.part === "menus"
                    anchors.fill: parent
                    Row { height: parent.height; spacing: 12; Sign { name: "speed"; size: 20 } Words { text: parts.strings.speed; textSize: Theme.tokens.type.label } }
                    Words { anchors.right: parent.right; text: "1.00x"; font.weight: Font.Bold }
                }
                Row {
                    visible: parts.part === "playlist"
                    height: parent.height
                    spacing: 12
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 64; height: 36; radius: 6; gradient: Gradient { GradientStop { position: 0; color: "#46617A" } GradientStop { position: 1; color: "#6B5A45" } } }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Label { text: "2026.12.27 - 21.04.mp4"; color: parts.glass.text; font.weight: Font.DemiBold; textSize: Theme.tokens.type.small }
                        Label { text: "2:00"; color: parts.glass.textMuted; textSize: Theme.tokens.type.caption }
                    }
                }
                Row {
                    visible: parts.part === "cut"
                    height: parent.height
                    spacing: 12
                    Sign { name: "start"; size: 24; filled: false; color: Theme.accent }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Label { text: parts.strings.cut_act_start; color: parts.glass.text; font.weight: Font.Bold; textSize: Theme.tokens.type.label }
                        Label { text: "0:48" + parts.strings.decimal + "00"; color: parts.glass.textMuted; textSize: Theme.tokens.type.small }
                    }
                }
                Column {
                    visible: parts.part === "settings"
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    spacing: 3
                    Label { text: parts.strings.textsize_title; color: parts.glass.text; font.weight: Font.Bold; textSize: Theme.tokens.type.label }
                    Label { width: parent.width; text: parts.strings.textsize_desc; color: parts.glass.textMuted; textSize: Theme.tokens.type.small }
                }
                Row {
                    visible: parts.part === "notices"
                    height: parent.height
                    spacing: 10
                    Sign { name: "check"; size: 20 }
                    Words { text: parts.strings.shot_saved }
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 10
            SizeStep {
                id: ownStep
                objectName: "textSizeOwn"
                settings: parts.settings
                percent: chosen.own || parts.sizes.all
                onMoved: percent => Theme.setTextSize(parts.part, percent)
            }
            TextButton { // there is always a way back, and it says where to
                objectName: "textSizeFollow"
                visible: chosen.own > 0
                implicitHeight: 40
                icon: "restart_alt"
                textColor: parts.colors.text
                controlColor: parts.colors.control
                text: parts.strings.textsize_reset
                Keys.onSpacePressed: clicked()
                onClicked: {
                    if (activeFocus) ownStep.takeFocus()
                    Theme.setTextSize(parts.part, 0)
                }
            }
        }
        Label {
            objectName: "textSizeState"
            width: parent.width
            wrapMode: Text.WordWrap
            text: chosen.own ? parts.strings.textsize_own : parts.strings.textsize_same
            color: parts.colors.textMuted
            textSize: Theme.tokens.type.small
        }
    }
}
