import QtQuick
import EchoPlay

// One short sentence at the top that goes away by itself.
Rectangle {
    id: toast
    TextSize.part: "notices"

    function show(message, ms) {
        toast.message = message
        visible = true
        hide.interval = ms || 4000
        hide.restart()
    }

    property string message: ""

    objectName: "toast"
    visible: false
    width: words.width + 32
    height: words.height + 20
    radius: height / 2
    color: Qt.alpha(Theme.tokens.glass.fill, Theme.popoverOpacity)
    border.width: 1
    border.color: Theme.tokens.glass.border
    Loader { // not before there is something to say: a Text item in Main.qml would hold up the window (Theme.fontsReady)
        id: words
        anchors.centerIn: parent
        active: toast.message !== "" && Theme.fontsReady
        sourceComponent: Label {
            objectName: "toastText"
            text: toast.message
            color: Theme.tokens.glass.text
            font.weight: Font.DemiBold
        }
    }
    Timer {
        id: hide
        onTriggered: toast.visible = false
    }
}
