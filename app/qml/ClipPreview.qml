import QtQuick
import EchoPlay

// The save screen's picture: the clip as it will look and sound. The player's own video, drawn a second time: nothing more is
// decoded. With a size limit, the same picture before and after (SizeTrial), with a line to pull between them.
Rectangle {
    id: preview

    required property var render // CutRender
    readonly property var cut: render.cut
    readonly property var mpv: cut.mpv
    readonly property var glass: render.glass
    property int index: 0 // the clip shown
    readonly property var part: render.parts[Math.min(index, render.parts.length - 1)] || {start: 0, end: 0}
    property bool playing: false
    property bool seeking: false // time-pos is still the old one
    property bool heard: false // the player sounds like the clip
    property bool comparing: false
    property real split: 0.5
    property real aspect: 16 / 9
    property bool wide: false // an upright slice can be taken out of it
    property real returnTo: 0 // where the clip screen's line was

    radius: 12
    color: "black"
    clip: true

    function measure() {
        const v = mpv.observed("video-params")
        if (!v || !(v.aspect > 0)) return
        aspect = (v.rotate || 0) % 180 === 0 ? v.aspect : 1 / v.aspect
        wide = aspect > 0.6 && !v.rotate && Math.abs((v.par || 1) - 1) < 0.01 // CutSaver::slice counts the file's own pixels
    }
    function choose(i) { index = i; comparing = false; begin() }
    function begin() {
        comparing = false
        hear()
        seeking = true
        mpv.command(["seek", part.start, "absolute+exact"])
        playing = true
        mpv.setProperty("pause", false)
    }
    function end() {
        if (!playing) return
        playing = false
        mpv.setProperty("pause", true)
    }
    // As the file will be: without the player's own mixer and its sound settings.
    function hear() {
        if (!heard) mpv.setProperty("af", (cut.window.appliedOptions.af || "").split(",").filter(f => f.startsWith("@top")).join(","))
        heard = true
        MixerController.hear(render.kept.map(t => t.id), render.treated ? render.levels() : render.plainLevels(), render.treated ? render.cleaned() : [], render.treated && render.limited, !render.treated)
    }
    function hearOwn() {
        if (!heard) return
        heard = false
        MixerController.hearOwn()
        mpv.setProperty("af", cut.ownSound())
        cut.window.holdPeaks()
    }
    function compare() {
        end()
        comparing = true
        const longest = render.join ? part : render.parts.reduce((a, b) => b.end - b.start > a.end - a.start ? b : a, part)
        const now = mpv.observed("time-pos") || 0
        SizeTrial.look(render.ui.cutPath, now > longest.start && now < longest.end ? now : (longest.start + longest.end) / 2, render.longest, render.limit * 1e6, render.kept.length > 0, render.upright)
    }
    readonly property string choices: JSON.stringify([render.goal, render.kept.map(t => t.id), render.levels(), render.cleaned(), render.limited])
    onChoicesChanged: if (heard) again.restart() // each write rebuilds the sound's filters, a short gap: not with every step of a slider
    Timer { id: again; interval: 250; onTriggered: if (preview.heard) preview.hear() }
    readonly property string size: render.limit + " " + render.longest + " " + render.upright
    onSizeChanged: if (comparing) { if (render.limit > 0 && !render.tooLong) trialSoon.restart(); else comparing = false }
    Timer { id: trialSoon; interval: 150; onTriggered: if (preview.comparing) preview.compare() }
    onComparingChanged: if (!comparing) SizeTrial.stop()

    readonly property bool shown: render.visible && render.phase === "idle"
    onShownChanged: {
        if (shown) {
            index = 0
            returnTo = cut.at
            mpv.observeProperty("video-params")
            measure()
            mpv.command(["seek", part.start, "absolute+exact"])
        } else {
            if (render.ui.cutOpen) end()
            else playing = false // another file took its place: that one plays
            comparing = false
            hearOwn()
            if (render.ui.cutOpen) cut.go(returnTo)
        }
    }
    Component.onDestruction: { SizeTrial.stop(); hearOwn() }
    Connections {
        target: preview.mpv
        function onPropertyChanged(name) { if (name === "video-params") preview.measure() }
        function onPlaybackRestarted() { preview.seeking = false }
    }
    Timer {
        running: preview.playing
        interval: 40
        repeat: true
        onTriggered: if (!preview.seeking && (preview.mpv.observed("time-pos") || 0) >= preview.part.end || (!preview.seeking && preview.mpv.observed("eof-reached") === true)) preview.end()
    }

    ShaderEffectSource { // the player's picture alone, without the black beside it
        id: video
        readonly property real itemAspect: preview.mpv.width / Math.max(1, preview.mpv.height)
        readonly property real w: itemAspect > preview.aspect ? preview.mpv.height * preview.aspect : preview.mpv.width
        readonly property real h: w / preview.aspect
        visible: preview.render.ui.hasVideo
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height * preview.aspect)
        height: width / preview.aspect
        sourceItem: preview.shown ? preview.mpv : null
        sourceRect: Qt.rect((preview.mpv.width - w) / 2, (preview.mpv.height - h) / 2, w, h)
        live: preview.shown && !preview.comparing
        smooth: true
    }
    Icon { visible: !preview.render.ui.hasVideo; anchors.centerIn: parent; name: "graphic_eq"; size: 48; color: preview.glass.textMuted }
    MouseArea { anchors.fill: parent; onClicked: if (!preview.comparing) preview.playing ? preview.end() : preview.begin() }

    Item { // an upright clip: what of the picture it keeps. Dragged, or a click beside it brings it there
        id: slice
        objectName: "cutSlice"
        readonly property real room: width - kept.width
        visible: preview.render.upright >= 0 && !preview.comparing
        anchors.fill: video
        function put(x) { preview.cut.slice = Math.max(0, Math.min(1, x / Math.max(1, room))) }
        Rectangle { width: kept.x; height: parent.height; color: Qt.alpha("black", 0.65) }
        Rectangle { x: kept.x + kept.width; width: parent.width - x; height: parent.height; color: Qt.alpha("black", 0.65) }
        Rectangle {
            id: kept
            objectName: "cutSliceKept"
            x: slice.room * preview.cut.slice
            width: height * 9 / 16
            height: parent.height
            color: "transparent"
            border.width: 2
            border.color: Theme.accent
        }
        MouseArea {
            property real grip: -1 // where on the slice it is held, -1: it is not
            property real from: 0
            property bool moved: false
            anchors.fill: parent
            preventStealing: true
            hoverEnabled: true
            cursorShape: mouseX >= kept.x && mouseX <= kept.x + kept.width ? Qt.SizeHorCursor : Qt.PointingHandCursor
            onPressed: mouse => {
                moved = false
                from = mouse.x
                grip = mouse.x >= kept.x && mouse.x <= kept.x + kept.width ? mouse.x - kept.x : -1
            }
            onPositionChanged: mouse => {
                if (!pressed || (!moved && Math.abs(mouse.x - from) < 4)) return
                moved = true
                slice.put(mouse.x - (grip < 0 ? kept.width / 2 : grip))
            }
            onClicked: mouse => {
                if (moved) return
                if (grip < 0) slice.put(mouse.x - kept.width / 2)
                else if (preview.playing) preview.end()
                else preview.begin()
            }
        }
    }

    Rectangle { // before and after
        id: both
        objectName: "cutCompare"
        visible: preview.comparing
        anchors.fill: parent
        color: "black"
        Image { anchors.fill: parent; fillMode: Image.PreserveAspectCrop; source: SizeTrial.before; cache: false }
        Item {
            x: parent.width * preview.split
            width: parent.width - x
            height: parent.height
            clip: true
            Image { x: -parent.x; width: both.width; height: both.height; fillMode: Image.PreserveAspectCrop; source: SizeTrial.after; cache: false }
        }
        Rectangle { visible: SizeTrial.state === "done"; x: parent.width * preview.split - 1; width: 3; height: parent.height; color: "white" }
        MouseArea {
            anchors.fill: parent
            enabled: SizeTrial.state === "done"
            cursorShape: Qt.SizeHorCursor
            preventStealing: true
            onPressed: mouse => preview.split = Math.max(0, Math.min(1, mouse.x / width))
            onPositionChanged: mouse => preview.split = Math.max(0, Math.min(1, mouse.x / width))
        }
        Tag { visible: SizeTrial.state === "done"; x: 10; y: 10; text: preview.render.strings.trial_before }
        Tag { visible: SizeTrial.state === "done"; x: parent.width - width - 10; y: 10; text: preview.render.limit + " MB" }
        Label {
            visible: SizeTrial.state === "busy" || SizeTrial.state === "failed"
            anchors.centerIn: parent
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: "white"
            text: SizeTrial.state === "busy" ? preview.render.strings.trial_busy : preview.render.strings.trial_failed
        }
    }
    component Tag: Rectangle {
        property alias text: words.text
        width: words.implicitWidth + 18
        height: 28
        radius: 8
        color: Qt.alpha("black", 0.7)
        Label { id: words; anchors.centerIn: parent; color: "white"; textSize: Theme.tokens.type.small; font.weight: Font.DemiBold }
    }

    TextButton {
        objectName: "cutPreviewPlay"
        visible: !preview.comparing
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 10
        controlColor: Qt.alpha("black", 0.7)
        textColor: "white"
        radius: 18
        icon: preview.playing ? "pause" : "play_arrow"
        iconFilled: true
        text: preview.playing ? preview.render.strings.pause : preview.render.strings.play
        onClicked: preview.playing ? preview.end() : preview.begin()
    }
    TextButton {
        objectName: "cutCompareButton"
        visible: preview.render.limit > 0 && !preview.render.tooLong && preview.render.ui.hasVideo
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10
        controlColor: Qt.alpha("black", 0.7)
        textColor: "white"
        radius: 18
        icon: preview.comparing ? "close" : "contrast"
        text: preview.comparing ? preview.render.strings.close : preview.render.strings.trial_show
        onClicked: preview.comparing ? preview.comparing = false : preview.compare()
    }
}
