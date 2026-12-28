import QtQuick
import EchoPlay

// One short sentence at the top that goes away by itself, with one button at most (Undo).
Rectangle {
    id: toast
    TextSize.part: "notices"

    function show(message, ms, action, run) {
        toast.message = message
        toast.action = action || ""
        toast.run = run || null
        visible = true
        hide.interval = ms || 4000
        hide.restart()
    }

    property string message: ""
    property string action: ""
    property var run: null

    objectName: "toast"
    visible: false
    width: words.width + (action === "" ? 32 : 22)
    height: words.height + (action === "" ? 20 : 12)
    radius: height / 2
    color: Qt.alpha(Theme.tokens.glass.fill, Theme.popoverOpacity)
    border.width: 1
    border.color: Theme.tokens.glass.border
    Loader { // not before there is something to say: a Text item in Main.qml would hold up the window (Theme.fontsReady)
        id: words
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        active: toast.message !== "" && Theme.fontsReady
        sourceComponent: Row {
            spacing: 10
            Label {
                objectName: "toastText"
                anchors.verticalCenter: parent.verticalCenter
                text: toast.message
                color: Theme.tokens.glass.text
                font.weight: Font.DemiBold
            }
            TextButton {
                objectName: "toastAction"
                visible: toast.action !== ""
                implicitHeight: 32
                radius: 16
                text: toast.action
                onClicked: {
                    toast.visible = false
                    toast.run()
                }
            }
        }
    }
    Timer {
        id: hide
        onTriggered: toast.visible = false
    }
}
