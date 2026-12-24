import QtQuick
import EchoPlay
import "Format.js" as Format

// Cutting parts out of a recording: bottom right, above the bar. While parts are being marked: the list, how their sound is
// saved, Save. While it saves: how far, Cancel. Then Show in folder and, the reason most people cut an instant replay,
// moving the long recording to the Recycle Bin: offered only once every part is written. Or why it failed; the marked parts
// are still there after that.
Popover {
    id: card

    required property var player // PlayerUi: cutParts, cutStart, cutHere(), saveCut(), clearCut()
    required property var window // Main.qml: trashClip()
    readonly property var glass: Theme.tokens.glass
    readonly property var strings: I18n.strings
    readonly property bool marking: CutSaver.state === "idle"
    readonly property bool saving: CutSaver.state === "saving"
    readonly property bool failed: CutSaver.state === "failed"
    readonly property bool open: player.cutStart >= 0 // a start is marked, its end is not
    readonly property int count: player.cutParts.length

    objectName: "cutCard"
    pointed: false
    width: 340
    implicitHeight: column.height + 32

    Timer {
        running: CutSaver.state === "done"
        interval: 60000
        onTriggered: CutSaver.dismiss()
    }
    Column {
        id: column
        x: 16
        y: 16
        width: parent.width - 32
        spacing: 12

        Row {
            spacing: 12
            Rectangle {
                width: 36
                height: 36
                radius: 10
                color: Qt.alpha(card.failed ? card.glass.warning : Theme.accent, 0.20)
                Icon {
                    anchors.centerIn: parent
                    name: card.failed ? "warning" : card.marking || card.saving ? "content_cut" : "check_circle"
                    size: 22
                    color: card.failed ? card.glass.warning : Theme.accent
                }
            }
            Column {
                width: column.width - 48
                spacing: 2
                Label {
                    objectName: "cutTitle"
                    width: parent.width - 20 // clear of the cross
                    wrapMode: Text.WordWrap
                    text: card.failed ? card.strings.cut_failed : card.saving ? card.strings.cut_saving
                          : card.marking ? card.strings.cut_title : card.strings.cut_saved.arg(CutSaver.outputs.length)
                    color: card.glass.text
                    font.pixelSize: Theme.tokens.type.label
                    font.weight: Font.Bold
                }
                Label {
                    objectName: "cutHint"
                    width: parent.width
                    wrapMode: card.failed || card.marking ? Text.WordWrap : Text.NoWrap
                    elide: card.failed || card.marking ? Text.ElideNone : Text.ElideMiddle
                    maximumLineCount: 4
                    text: {
                        if (card.failed) return CutSaver.error
                        if (card.marking) return (card.open ? card.strings.cut_mark_end : card.strings.cut_mark_next).arg(card.player.cutKey)
                        return CutSaver.outputs.length ? CutSaver.outputs[CutSaver.outputs.length - 1].split(/[\\/]/).pop() : ""
                    }
                    color: card.glass.textMuted
                    font.pixelSize: Theme.tokens.type.small
                }
            }
        }

        // The part whose end is still open.
        Rectangle {
            visible: card.marking && card.open
            width: parent.width
            height: 40
            radius: 10
            color: Qt.alpha(Theme.accent, 0.14)
            Label {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: Format.time(card.player.cutStart) + " –"
                color: card.glass.text
                font.weight: Font.DemiBold
                font.features: {"tnum": 1}
            }
            TextButton { // the last seconds of an instant replay: no need to wait for the end
                objectName: "cutToEnd"
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 32
                fontSize: Theme.tokens.type.small
                text: card.strings.cut_to_end
                onClicked: card.player.cutTo(card.player.duration)
            }
        }
        ListView {
            objectName: "cutParts"
            visible: card.marking && card.count > 0
            width: parent.width
            height: Math.min(contentHeight, 5 * 36)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: card.player.cutParts
            onCountChanged: positionViewAtEnd()
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                objectName: "cutPart-" + index
                width: ListView.view.width
                height: 36
                Rectangle {
                    anchors.fill: parent
                    radius: 8
                    color: Qt.alpha(card.glass.text, rowMouse.containsMouse ? 0.08 : 0)
                }
                MouseArea { // plays from its start: is it the right moment?
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: card.player.seekTo(row.modelData.start, true)
                }
                Label {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: Format.time(row.modelData.start) + " – " + Format.time(row.modelData.end)
                    color: card.glass.text
                    font.weight: Font.DemiBold
                    font.features: {"tnum": 1}
                }
                Label {
                    anchors.right: removeButton.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: Format.time(row.modelData.end - row.modelData.start)
                    color: card.glass.textMuted
                    font.pixelSize: Theme.tokens.type.small
                    font.features: {"tnum": 1}
                }
                IconButton {
                    id: removeButton
                    objectName: "cutRemove-" + row.index
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: 28
                    height: 28
                    iconSize: 18
                    icon: "remove"
                    tip: card.strings.cut_remove
                    onClicked: card.player.removeCut(row.index)
                }
            }
        }
        Segmented {
            objectName: "cutSound"
            visible: card.marking && card.count > 0 && MixerController.tracks.length > 1
            width: parent.width
            equal: true
            options: [{value: false, label: card.strings.cut_separate}, {value: true, label: card.strings.cut_mixed}]
            value: PlayerSettings.cutMixed
            onChosen: value => PlayerSettings.cutMixed = value
        }
        TextButton {
            objectName: "cutSave"
            visible: card.marking && card.count > 0 && !card.open
            width: parent.width
            style: "primary"
            text: card.strings.cut_save.arg(card.count)
            onClicked: card.player.saveCut()
        }

        Rectangle {
            visible: card.saving
            width: parent.width
            height: 4
            radius: 2
            color: card.glass.track
            Rectangle {
                width: parent.width * CutSaver.progress
                height: parent.height
                radius: 2
                color: Theme.accent
            }
        }
        TextButton {
            visible: card.saving
            objectName: "cutCancel"
            text: card.strings.cancel
            onClicked: CutSaver.cancel()
        }
        TextButton {
            objectName: "cutShowInFolder"
            visible: CutSaver.state === "done"
            width: parent.width
            style: "primary"
            text: card.strings.show_in_folder
            onClicked: MediaFiles.showInFolder(CutSaver.outputs[0])
        }
        TextButton {
            objectName: "cutTrash"
            visible: CutSaver.state === "done"
            width: parent.width
            icon: "delete"
            text: card.strings.cut_trash
            onClicked: {
                const recording = CutSaver.file
                CutSaver.dismiss()
                card.window.trashClip(recording)
            }
        }
    }
    IconButton { // while marking: forgets the marks
        visible: !card.saving
        objectName: "cutClose"
        x: card.width - width - 6
        y: 6
        width: 28
        height: 28
        iconSize: 18
        icon: "close"
        tip: card.strings.close
        onClicked: card.marking ? card.player.clearCut() : CutSaver.dismiss()
    }
}
