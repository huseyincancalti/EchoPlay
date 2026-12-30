import QtQuick
import EchoPlay
import "Format.js" as Format

// Taking clips out of the playing recording, for someone who never edited a video. Below the picture: the clips, one strip of
// the whole recording with the clip in orange on it, and one row of buttons in the order of time: from the very beginning, start
// here, play, end here, to the very end. Pointing at one shows on the strip what it would do. What few need (single frames, a
// typed time, zoom, the sounds) is one click away under "Fine tuning". "Save clips" opens CutRender.
// Nothing here touches the recording, and every change is kept in CutMarks: there is nothing to save or lose.
// Why so: docs/design/clip-screen.md
Item {
    id: cutter
    TextSize.part: "cut"

    required property var ui
    readonly property var window: ui.window
    readonly property var mpv: ui.mpv
    readonly property var glass: Theme.tokens.glass
    readonly property var strings: I18n.strings
    readonly property color raised: Qt.tint(glass.fill, Qt.alpha(glass.text, 0.10))
    readonly property real duration: ui.duration
    readonly property real frame: {
        const fps = ui.framesPerSecond
        return fps > 1 ? 1 / fps : 1 / 60
    }
    readonly property bool roomy: width >= 1040 * TextSize.scale // room for every word
    readonly property bool tight: width < 800 * TextSize.scale
    readonly property bool low: height < 660
    readonly property bool tiny: height < 440 // the least Windows lets the window have: only the times
    readonly property real videoTop: topBar.y + topBar.height
    readonly property real videoBottom: dock.height

    // The clips: [{start, end, name}] in seconds, in time order. Always a new array, but for a name being typed.
    property var parts: []
    property int current: 0
    readonly property var part: parts[current] || null
    property var undone: []
    property var history: []
    property string savedAs: "" // ranges(), when they were last saved as clips
    property string popup: ""   // "add" or "more"
    property bool rendering: false // CutRender is open
    property string removed: ""    // "2 was taken off the list": with Undo beside it

    property real at: 0          // the playhead
    property bool playing: false // from the line: inside the clip up to its end, outside it on and on
    property bool outside: false // it started outside
    property var ghost: null     // {start, end, why, by}: what the choice under the pointer (by) would do
    property string said: ""     // what the last button did, for a moment
    Timer { id: saidFor; interval: 4000; onTriggered: cutter.said = "" }
    property bool moving: false  // the whole clip is being dragged
    property real viewFrom: 0    // what the close strip shows
    property real viewTo: 1
    property bool reordered: false // the clip just added is not the last one: its number may surprise
    property bool touched: false // an edge was moved: the hint has done its work
    property var lanes: ui.tracks.slice(0, 4).map(t => t.id) // the sounds with a wave, four at most
    readonly property bool fineOpen: PlayerSettings.cut.fine // "Fine tuning": what few need
    readonly property var shownLanes: PlayerSettings.cut.waves && height >= 520 ? ui.tracks.filter(t => lanes.includes(t.id)) : []
    readonly property var laneColors: ["#FFB27A", "#7CC7FF", "#B9E08A", "#E3A6FF"]
    readonly property alias film: filmFrames

    objectName: "cutScreen"

    // --- the marks
    function ranges() { return JSON.stringify(parts.map(p => [p.start, p.end])) }
    function snapshot() { return JSON.stringify([parts, current]) }
    property bool own: false // the clip that is ready at the start is nobody's work yet: not kept, and nothing is written over
    function keep() { if (own) CutMarks.keep(ui.cutPath, duration, parts, savedAs !== "" && savedAs === ranges()) }
    function change(edit) { // one step to undo
        own = true
        history = history.concat([snapshot()]).slice(-200)
        undone = []
        removed = said = ""
        reordered = false
        edit()
        keep()
    }
    function setParts(list, chosen) { // chosen: the part that stays the current one
        list.sort((a, b) => a.start - b.start)
        current = -1
        parts = numbered(list)
        current = Math.max(0, list.indexOf(chosen))
    }
    // A clip nobody named is called by its number, which is its place in the recording: "... - clip 2" is the one marked 2.
    readonly property var ownName: {
        const base = ui.cutPath.replace(/\\/g, "/").split("/").pop().replace(/\.[^.]*$/, "").slice(0, 200)
        return strings.cut_clip_name.replace("%1", () => base).split("%2")
    }
    function numbered(list) {
        const [before, after] = ownName
        return list.map((p, i) => {
            const given = p.name !== "" && !(p.name.startsWith(before) && p.name.endsWith(after) && /^\d+$/.test(p.name.slice(before.length, p.name.length - after.length)))
            const name = before + (i + 1) + after
            return given || p.name === name ? p : Object.assign({}, p, {name: name})
        })
    }
    function add(start, end) {
        const from = Math.min(Math.max(0, start), Math.max(0, duration - 0.2))
        const added = {start: from, end: Math.min(duration, Math.max(end, from + 0.2)), name: ""}
        change(() => setParts(parts.concat([added]), added))
        reordered = current < parts.length - 1
        go(added.start)
        fit()
    }
    // Where "Add a clip" puts one: chosen in its menu, remembered.
    readonly property var places: {
        const s = PlayerSettings.cut.seconds
        return {here: [at - s / 2, at + s / 2], before: [at - s, at], first: [0, s], last: [duration - s, duration]}
    }
    function shownAt(range) { // as add() would do it
        const start = Math.min(Math.max(0, range[0]), Math.max(0, duration - 0.2))
        return {start: start, end: Math.min(duration, Math.max(range[1], start + 0.2))}
    }
    function addAt(place) { // out here: choosing makes the menu's rows anew, and a row's own code would end with it
        const range = places[place]
        act(() => { PlayerSettings.setCut("place", place); add(range[0], range[1]) })
    }
    function addHere() { const half = PlayerSettings.cut.seconds / 2; add(at - half, at + half) }
    function edited(edge, seconds) { // a new part object: undo keeps the old one
        const p = Object.assign({}, part, {saved: false}) // another clip than the saved one
        if (edge === "start") p.start = Math.min(Math.max(0, seconds), p.end - 0.2)
        else p.end = Math.min(Math.max(p.start + 0.2, seconds), duration)
        return p
    }
    function putEdge(edge, seconds) {
        if (!part) return
        const p = edited(edge, seconds)
        const list = parts.slice()
        list[current] = p
        parts = list
        go(p[edge])
    }
    // This edge at that moment. Beyond the other edge the whole clip goes there, as long as it was.
    function placed(edge, seconds) {
        const p = Object.assign({}, part, {saved: false}), length = p.end - p.start
        if (edge === "start") {
            p.start = Math.min(seconds, duration - 0.2)
            if (seconds >= part.end - 0.2) p.end = Math.min(duration, seconds + length)
        } else {
            p.end = Math.max(seconds, 0.2)
            if (seconds <= part.start + 0.2) p.start = Math.max(0, seconds - length)
        }
        return p
    }
    function putPart(p) {
        const list = parts.slice()
        list[current] = p
        setParts(list, p)
    }
    function edgeTo(edge, seconds) {
        if (!part) return
        const p = placed(edge, seconds)
        change(() => putPart(p))
        touched = true
        said = (edge === "start" ? strings.cut_said_start : strings.cut_said_end).arg(Format.exact(p[edge], strings))
        saidFor.restart()
        go(p[edge])
        fit()
    }
    function stepEdge(edge, frames) { change(() => putEdge(edge, part[edge] + frames * frame)); fit() }
    function remove() {
        if (!part) return
        const number = current + 1
        change(() => {
            parts = numbered(parts.filter((p, i) => i !== current))
            current = Math.max(0, Math.min(current, parts.length - 1))
        })
        removed = strings.cut_removed.arg(number)
        if (part) go(part.start)
        fit()
    }
    function removeAll() {
        change(() => { parts = []; current = 0 })
        removed = strings.cut_removed_all
        fit()
    }
    function travel(from, to) { // undo, redo
        if (from.length === 0) return
        to.push(snapshot())
        const state = JSON.parse(from.pop())
        parts = state[0]
        current = state[1]
        historyChanged()
        undoneChanged()
        removed = ""
        keep()
        if (part && (at < part.start || at > part.end)) go(part.start)
        fit()
    }
    function undo() { travel(history, undone) }
    function redo() { travel(undone, history) }
    function choose(index) {
        current = Math.max(0, Math.min(index, parts.length - 1))
        if (part) go(part.start)
        fit()
    }

    // --- the picture. One exact seek at a time, always to the newest place: a drag never piles them up.
    // From the first of them on the sound has the recording's own loudness (window.hearing), as the clips do.
    property real wantedAt: -1
    property bool rough: false // while the whole recording is dragged through: the nearest key frame, at once
    function go(seconds) {
        window.hearing = "cut"
        if (playing) stopPlaying()
        at = Math.min(Math.max(0, seconds), duration)
        wantedAt = at
        if (!seekRuns.running) sendSeek()
    }
    // One picture on or back, by mpv's own count: a recording's pictures are not all equally long (games drop some), and a step
    // reckoned from the frame rate landed one too far now and then. One at a time: mpv only guesses at several. A few presses wait their turn, not more, or a
    // held key would run on after it is let go.
    property int steps: 0
    property bool follows: false // the line goes where the step landed
    function step(count) {
        if (!ui.hasVideo) { go(at + count * frame); return }
        window.hearing = "cut"
        if (playing) stopPlaying()
        steps = Math.min(4, Math.max(-4, steps + count))
        if (!seekRuns.running) sendSeek()
    }
    function sendSeek() {
        if (wantedAt < 0 && steps !== 0) {
            follows = true
            const way = Math.sign(steps)
            mpv.command(["frame-step", way, "seek"])
            steps -= way
            seekRuns.restart()
        }
        if (wantedAt < 0) return
        follows = false
        // At the very end there is no frame to show: the last one.
        mpv.command(["seek", Math.min(wantedAt, Math.max(0, duration - frame)), rough ? "absolute+keyframes" : "absolute+exact"])
        wantedAt = -1
        seekRuns.restart()
    }
    Timer { // no answer: go on. But not into a seek that still runs, on a busy computer: mpv would lose the step.
        id: seekRuns
        interval: 700
        onTriggered: if (cutter.mpv.observed("seeking") === true) restart(); else cutter.sendSeek()
    }
    Connections {
        target: cutter.mpv
        function onPropertyChanged(name, value) {
            if (name === "time-pos" && cutter.follows && !cutter.playing && typeof value === "number") cutter.at = value
        }
        function onPlaybackRestarted() {
            if (!seekRuns.running) return
            seekRuns.stop()
            cutter.sendSeek()
        }
    }
    function stopPlaying() {
        playing = false
        mpv.setProperty("pause", true)
    }
    function togglePlay() {
        if (playing) { stopPlaying(); at = mpv.observed("time-pos") || at; return }
        if (part && Math.abs(at - part.end) < 0.05) go(part.start) // it was just seen: once more
        window.hearing = "cut"
        outside = !!part && (at < part.start - 0.001 || at > part.end)
        playing = true
        started = false
        mpv.setProperty("pause", false)
    }
    property bool started: false // mpv has said so: until then "paused" is the old answer, and a new sound (window.hearing) makes it a late one
    Timer {
        running: cutter.playing
        interval: 30
        repeat: true
        onTriggered: {
            if (seekRuns.running) return // still where it was before
            if (cutter.mpv.observed("pause") === false) cutter.started = true
            if (!cutter.started) return
            cutter.at = cutter.mpv.observed("time-pos") || 0
            if (cutter.part && !cutter.outside && cutter.at >= cutter.part.end) cutter.go(cutter.part.end)
            else if (cutter.mpv.observed("eof-reached") === true || cutter.mpv.observed("pause") === true) cutter.stopPlaying()
        }
    }

    // --- the close strip's view
    function show(from, to) {
        viewMove.stop()
        fromMove.to = from
        toMove.to = to
        viewMove.start()
    }
    // The whole recording, unless the clip would be too small on it to take hold of. A view chosen by hand stays; only a clip
    // outside it moves it.
    property real chosenView: -1 // s, by the zoom; -1: none
    readonly property bool zoomed: viewTo - viewFrom < duration - 0.01
    function fit() {
        if (!part) { chosenView = -1; show(0, duration); return }
        const length = part.end - part.start
        let seen = Math.min(duration, chosenView > 0 ? Math.max(chosenView, length * 1.1) : Math.max(4, length * strip.width / 64))
        if (chosenView < 0 && seen > duration * 0.7) seen = duration // nearly all of it: then all of it
        const inside = part.start >= viewFrom && part.end <= viewFrom + seen && !strip.fine
        const from = inside ? viewFrom : (part.start + part.end - seen) / 2
        const start = Math.min(Math.max(0, from), duration - seen)
        show(start, start + seen)
    }
    function zoom(factor, around) {
        const seen = Math.min(duration, Math.max(2, (viewTo - viewFrom) * factor))
        chosenView = seen >= duration ? -1 : seen
        const place = (around - viewFrom) / (viewTo - viewFrom)
        const start = Math.min(Math.max(0, around - seen * place), duration - seen)
        show(start, start + seen)
    }
    ParallelAnimation {
        id: viewMove
        NumberAnimation { id: fromMove; target: cutter; property: "viewFrom"; duration: 240; easing.type: Easing.OutCubic }
        NumberAnimation { id: toMove; target: cutter; property: "viewTo"; duration: 240; easing.type: Easing.OutCubic }
    }

    // --- opening and leaving
    property bool wasPaused: true
    property var loop: [] // the A-B loop's ends, given back when this closes
    property var levels: ({}) // each sound's volume in clips with one sound, by track; none: the player's own
    property var cleaned: ({}) // and which are cleaned, the same way
    property real slice: 0.5 // which part of a wide picture an upright clip keeps: 0 the left end, 1 the right end
    property var limited: undefined // sudden loud moments pressed down; undefined: as in the settings
    property var trackOff: [] // the tracks left out of the clips: for this visit only, so none goes missing unnoticed later
    Component.onCompleted: {
        wasPaused = ui.paused
        loop = [ui.loopA, ui.loopB]
        mpv.observeProperty("eof-reached")
        mpv.observeProperty("seeking")
        // The clip's end may be the recording's: neither the next video nor a loop while cutting.
        mpv.setProperty("keep-open", "always")
        mpv.setProperty("loop-file", "no")
        mpv.setProperty("ab-loop-a", "no")
        mpv.setProperty("ab-loop-b", "no")
        mpv.setProperty("pause", true)
        at = mpv.observed("time-pos") || 0
        const marks = CutMarks.marks(ui.cutPath, duration)
        if (marks.parts) {
            parts = numbered(JSON.parse(JSON.stringify(marks.parts))) // our own objects: what C++ hands out is copied on every read
            touched = own = true
            if (marks.saved) savedAs = ranges()
            const here = parts.findIndex(p => at >= p.start && at <= p.end)
            current = here >= 0 ? here : Math.max(0, parts.findIndex(p => !p.saved))
        } else {
            own = false
            setParts([{start: Math.max(0, at - 5), end: Math.min(duration, at + 5), name: ""}], null)
            follows = true // the picture stays where they came for. No jump: with the sound left as it is (window.hearing), a look in here and back costs nothing
        }
        viewFrom = 0
        viewTo = duration
        fit()
        forceActiveFocus()
    }
    Component.onDestruction: {
        for (const name of ["keep-open", "loop-file"]) if (window.appliedOptions[name] !== undefined) mpv.setProperty(name, window.appliedOptions[name])
        window.hearing = ""
        if ((mpv.observed("path") || "") === ui.cutPath) ["ab-loop-a", "ab-loop-b"].forEach((name, i) => { if (loop[i] >= 0) mpv.setProperty(name, String(loop[i])) })
        if (!wasPaused) mpv.setProperty("pause", false)
    }
    // Marks nobody saved as clips yet: they stay in CutMarks, but leaving asks first.
    readonly property bool unsaved: own && parts.length > 0 && savedAs !== ranges()
    property var leaving: null // what goes on after "Leave", while the question is there
    function askToLeave(then) {
        if (playing) stopPlaying()
        popup = ""
        leaving = then
    }
    function leave() {
        if (unsaved) askToLeave(() => { window.showToast(strings.cut_kept, 4000); ui.cutOpen = false })
        else ui.cutOpen = false
    }
    // The top thing closes first.
    function closeTop() {
        if (CutSaver.state === "saving") return
        if (leaving) leaving = null
        else if (popup !== "") popup = ""
        else if (rendering) { if (!render.closeTop()) back() }
        else leave()
    }
    function openRender() {
        if (parts.length === 0) return
        popup = ""
        if (playing) stopPlaying()
        rendering = true
    }
    function back() { // from CutRender
        CutSaver.dismiss()
        rendering = false
        forceActiveFocus()
    }
    // Every button goes through here: the keys work again after it, and an open menu closes.
    function act(run) {
        forceActiveFocus()
        popup = ""
        ghost = null
        run()
    }

    // Laid over the player's own keys, which are off meanwhile (Main.qml). A text field takes what it needs first.
    component Key: Shortcut { context: Qt.ApplicationShortcut; enabled: !cutter.rendering && !cutter.leaving }
    Key { sequence: "Space"; onActivated: cutter.togglePlay() }
    Key { sequence: "Left"; onActivated: cutter.step(-1) }
    Key { sequence: "Right"; onActivated: cutter.step(1) }
    Key { sequence: "Shift+Left"; onActivated: cutter.go(cutter.at - 1) }
    Key { sequence: "Shift+Right"; onActivated: cutter.go(cutter.at + 1) }
    Key { sequence: "I"; onActivated: cutter.edgeTo("start", cutter.at) }
    Key { sequence: "Shift+I"; onActivated: cutter.edgeTo("start", 0) }
    Key { sequence: "O"; onActivated: cutter.edgeTo("end", cutter.at) }
    Key { sequence: "Shift+O"; onActivated: cutter.edgeTo("end", cutter.duration) }
    Key { sequence: "N"; onActivated: cutter.addAt(PlayerSettings.cut.place) }
    Key { sequence: "Delete"; onActivated: cutter.remove() }
    Key { sequence: "Home"; onActivated: if (cutter.part) cutter.go(cutter.part.start) }
    Key { sequence: "End"; onActivated: if (cutter.part) cutter.go(cutter.part.end) }
    Key { sequence: "PgUp"; onActivated: cutter.choose(cutter.current - 1) }
    Key { sequence: "PgDown"; onActivated: cutter.choose(cutter.current + 1) }
    Key { sequences: ["+", "="]; onActivated: cutter.zoom(0.5, cutter.at) }
    Key { sequence: "-"; onActivated: cutter.zoom(2, cutter.at) }
    Key { sequence: "Ctrl+S"; onActivated: cutter.openRender() }
    Key { sequences: ["F1", "?"]; onActivated: cutter.popup = cutter.popup === "keys" ? "" : "keys" }
    Key { sequence: "Ctrl+Z"; onActivated: cutter.undo() }
    Key { sequences: ["Ctrl+Y", "Ctrl+Shift+Z"]; onActivated: cutter.redo() }

    FilmFrames { id: filmFrames; file: cutter.ui.hasVideo ? cutter.ui.cutPath : "" }
    SoundPeaks { id: soundPeaks; file: PlayerSettings.cut.waves ? cutter.ui.cutPath : "" }
    Timer { // the waves in sight, once the view rests
        id: peaksWanted
        interval: 150
        onTriggered: soundPeaks.want(cutter.shownLanes.map(t => t.id), cutter.viewFrom, cutter.viewTo)
    }
    onViewFromChanged: peaksWanted.restart()
    onViewToChanged: peaksWanted.restart()
    onShownLanesChanged: peaksWanted.restart()

    MouseArea { // the picture: a click plays the clip or pauses it, or closes a menu
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton // the player's right-click menu would open underneath
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton) return
            const menu = cutter.popup !== ""
            cutter.act(() => { if (!menu) cutter.togglePlay() })
        }
        onWheel: wheel => {
            cutter.ui.flashVolume()
            cutter.mpv.command(["add", "volume", wheel.angleDelta.y > 0 ? 5 : -5])
        }
    }

    // --- top
    Rectangle {
        id: topBar
        y: cutter.ui.fullScreen ? 0 : 40 // below the title bar
        width: parent.width
        height: 50
        color: cutter.glass.fill
        MouseArea { anchors.fill: parent }
        TextButton {
            objectName: "cutBack"
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            style: "plain"
            icon: "arrow_back"
            iconSize: 20
            text: cutter.strings.cut_back
            onClicked: cutter.act(cutter.leave)
        }
        Row {
            visible: cutter.width >= 700 * TextSize.scale
            anchors.centerIn: parent
            spacing: 10
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: cutter.strings.cut_title
                color: cutter.glass.text
                textSize: Theme.tokens.type.title
                font.weight: Font.Bold
            }
            Rectangle { // new in 2.3
                objectName: "cutExperimental"
                anchors.verticalCenter: parent.verticalCenter
                width: experimental.width + 16
                height: 22
                radius: 11
                color: "transparent"
                border.width: 1
                border.color: cutter.glass.warning
                Label {
                    id: experimental
                    anchors.centerIn: parent
                    text: cutter.strings.cut_experimental
                    color: cutter.glass.warning
                    textSize: Theme.tokens.type.caption
                    font.weight: Font.DemiBold
                }
            }
        }
        TextButton {
            objectName: "cutRender"
            visible: cutter.parts.length > 0
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            style: "primary"
            icon: "arrow_forward"
            iconAfter: true
            iconSize: 20
            text: cutter.strings.cut_save
            onClicked: cutter.act(cutter.openRender)
        }
    }

    // --- bottom
    component ToolButton: TextButton {
        implicitHeight: 38
        padding: 11
        fontWeight: Font.DemiBold
        fontSize: Theme.tokens.type.body
        iconSize: 20
        Accessible.ignored: !visible
    }
    component Badge: Rectangle {
        property int value
        property bool lit: false
        width: 21
        height: 21
        radius: 11
        color: lit ? Theme.accent : "#FFFFFF"
        Label {
            anchors.centerIn: parent
            text: parent.value
            color: parent.lit ? Theme.onAccent : "#111111"
            textSize: Theme.tokens.type.small
            font.weight: Font.Bold
        }
    }
    component Playhead: Rectangle {
        width: 3
        radius: 1.5
        color: "#FFFFFF"
        border.width: 0
        Rectangle { z: -1; anchors.fill: parent; anchors.margins: -1; radius: 2; color: "#73000000" }
    }

    Rectangle {
        id: dock
        anchors.bottom: parent.bottom
        width: parent.width
        height: column.height + 20
        color: cutter.glass.fill
        MouseArea { // empty parts: only the menus close
            anchors.fill: parent
            onPressed: cutter.act(() => {})
            onWheel: wheel => wheel.accepted = true
        }
        Column {
            id: column
            x: 16
            y: 10
            width: parent.width - 32

            Item { // the clips, and what to do with them
                id: tabs
                width: parent.width
                height: 38
                ListView {
                    id: tabList
                    objectName: "cutTabs"
                    width: Math.min(contentWidth, tools.x - addButton.width - addWhere.width - 16)
                    height: parent.height
                    orientation: ListView.Horizontal
                    spacing: 8
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: cutter.parts.length
                    currentIndex: cutter.current
                    onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                    highlightFollowsCurrentItem: false
                    delegate: Rectangle {
                        id: tab
                        required property int index
                        readonly property var part: cutter.parts[index] || {start: 0, end: 0}
                        readonly property bool chosen: index === cutter.current
                        objectName: "cutTab-" + index
                        width: tabRow.width + 20
                        height: 38
                        radius: 11
                        color: chosen ? Qt.alpha(Theme.accent, 0.18) : cutter.glass.control
                        border.width: chosen ? 2 : 0
                        border.color: Theme.accent
                        activeFocusOnTab: true
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: cutter.strings.cut_clip_n.arg(index + 1) + ", " + tabTime.text + (part.saved ? ", " + cutter.strings.cut_tab_saved : "")
                        Accessible.checked: chosen
                        Keys.onReturnPressed: cutter.choose(index)
                        FocusRing { target: tab; targetRadius: tab.radius }
                        MouseArea { anchors.fill: parent; onClicked: cutter.act(() => cutter.choose(tab.index)) }
                        Row {
                            id: tabRow
                            x: 10
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Badge { value: tab.index + 1; lit: tab.chosen; anchors.verticalCenter: parent.verticalCenter }
                            Icon {
                                objectName: "cutTabSaved"
                                visible: !!tab.part.saved
                                anchors.verticalCenter: parent.verticalCenter
                                name: "check"
                                size: 18
                                color: cutter.glass.success
                            }
                            Label {
                                id: tabTime
                                anchors.verticalCenter: parent.verticalCenter
                                text: Format.length(tab.part.end - tab.part.start, cutter.strings)
                                color: cutter.glass.text
                                font.weight: Font.DemiBold
                                font.features: {"tnum": 1}
                            }
                            IconButton {
                                objectName: "cutRemove"
                                visible: tab.chosen
                                width: 26
                                height: 26
                                iconSize: 18
                                icon: "close"
                                color: cutter.glass.textMuted
                                tip: cutter.strings.cut_remove
                                onClicked: cutter.act(cutter.remove)
                            }
                        }
                    }
                }
                ToolButton {
                    id: addButton
                    objectName: "cutAdd"
                    x: tabList.width + (tabList.count > 0 ? 8 : 0)
                    controlColor: Qt.alpha(Theme.accent, 0.20)
                    borderColor: Theme.accent
                    icon: "add"
                    text: cutter.tight ? "" : cutter.strings.cut_add
                    Accessible.name: cutter.strings.cut_add
                    onClicked: cutter.act(() => cutter.add(...cutter.places[PlayerSettings.cut.place]))
                    HoverHandler { // what it would do, on the strip
                        onHoveredChanged: {
                            if (hovered) cutter.ghost = Object.assign(cutter.shownAt(cutter.places[PlayerSettings.cut.place]), {why: cutter.strings.cut_add_ghost, by: addButton})
                            else if (cutter.ghost && cutter.ghost.by === addButton) cutter.ghost = null
                        }
                    }
                }
                ToolButton { // another place, or another length
                    id: addWhere
                    objectName: "cutAddWhere"
                    x: addButton.x + addButton.width + 4
                    padding: 7
                    controlColor: Qt.alpha(Theme.accent, 0.20)
                    borderColor: Theme.accent
                    icon: cutter.popup === "add" ? "expand_less" : "expand_more"
                    Accessible.name: cutter.strings.cut_add_ask
                    onClicked: {
                        const open = cutter.popup === "add"
                        cutter.act(() => cutter.popup = open ? "" : "add")
                    }
                }
                Row { // what the strip shows, or what to do next
                    id: hint
                    readonly property real room: tools.x - addWhere.x - addWhere.width
                    visible: hintText.text !== "" && width < room - 16
                    x: Math.max(addWhere.x + addWhere.width + 8, Math.min(tools.x - width - 8, (parent.width - width) / 2))
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Icon {
                        visible: name !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        name: cutter.ghost ? "" : strip.fine ? "zoom_in" : cutter.moving ? "swipe" : cutter.said !== "" ? "check" : ""
                        size: 19
                        color: cutter.glass.textMuted
                    }
                    Label {
                        id: hintText
                        objectName: "cutHint"
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideNone
                        text: cutter.ghost ? cutter.ghost.why
                              : !cutter.part ? cutter.strings.cut_hint_empty
                              : cutter.moving ? cutter.strings.cut_hint_move
                              : strip.fine ? cutter.strings.cut_hint_fine
                              : strip.edge !== "" ? cutter.strings.cut_hint_hold
                              : cutter.said !== "" ? cutter.said
                              : cutter.reordered ? cutter.strings.cut_hint_order
                              : !cutter.touched ? cutter.strings.cut_hint_first
                              : cutter.strings.cut_hint_range.arg(cutter.current + 1).arg(Format.exact(cutter.part.start, cutter.strings)).arg(Format.exact(cutter.part.end, cutter.strings))
                        color: cutter.ghost || cutter.said !== "" || !cutter.touched ? cutter.glass.text : cutter.glass.textMuted
                    }
                }
                Row {
                    id: tools
                    anchors.right: parent.right
                    ToolButton {
                        objectName: "cutKeys"
                        style: cutter.popup === "keys" ? "control" : "plain"
                        padding: 9
                        icon: "keyboard"
                        Accessible.name: cutter.strings.cut_keys
                        onClicked: {
                            const open = cutter.popup === "keys"
                            cutter.act(() => cutter.popup = open ? "" : "keys")
                        }
                    }
                    ToolButton { // one layer down, and only one: everything that is not needed for a clip
                        objectName: "cutFine"
                        style: cutter.fineOpen ? "control" : "plain"
                        icon: "tune"
                        iconFilled: cutter.fineOpen
                        text: cutter.tight ? "" : cutter.strings.cut_fine
                        Accessible.name: cutter.strings.cut_fine
                        onClicked: cutter.act(() => PlayerSettings.setCut("fine", !cutter.fineOpen))
                    }
                    component Step: ToolButton {
                        property bool can
                        style: "plain"
                        opacity: can ? 1 : 0.4
                        padding: 9
                        iconSize: 22
                    }
                    Step {
                        objectName: "cutUndo"
                        can: cutter.history.length > 0
                        icon: "undo"
                        text: cutter.roomy ? cutter.strings.cut_undo : ""
                        Accessible.name: cutter.strings.cut_undo
                        onClicked: cutter.act(cutter.undo)
                    }
                    Step {
                        objectName: "cutRedo"
                        can: cutter.undone.length > 0
                        visible: can || !cutter.tight
                        icon: "redo"
                        Accessible.name: cutter.strings.cut_redo
                        onClicked: cutter.act(cutter.redo)
                    }
                }
            }

            Item { width: 1; height: cutter.low ? 22 : 30 } // the playhead's time stands here
            Item { // the clip up close
                id: strip
                objectName: "cutStrip"
                readonly property real pictures: cutter.low ? 44 : 64
                readonly property real perSecond: width / Math.max(0.001, cutter.viewTo - cutter.viewFrom)
                readonly property real startX: cutter.part ? (cutter.part.start - cutter.viewFrom) * perSecond : 0
                readonly property real endX: cutter.part ? (cutter.part.end - cutter.viewFrom) * perSecond : 0
                property string edge: "" // being dragged: "start", "end"
                property bool fine: false // held still: one screen is 3 s
                x: 20
                width: parent.width - 40
                height: pictures + cutter.shownLanes.length * 20 + (cutter.shownLanes.length > 0 ? 4 : 0)

                FilmStrip {
                    width: parent.width
                    height: strip.pictures
                    frames: filmFrames
                    from: cutter.viewFrom
                    to: cutter.viewTo
                }
                Repeater {
                    model: cutter.shownLanes
                    Item {
                        id: lane
                        required property var modelData
                        required property int index
                        objectName: "cutLane-" + index
                        y: strip.pictures + 4 + index * 20
                        width: strip.width
                        height: 20
                        SoundWave {
                            anchors.fill: parent
                            peaks: soundPeaks
                            track: lane.modelData.id
                            from: cutter.viewFrom
                            to: cutter.viewTo
                            color: cutter.laneColors[lane.index % 4]
                        }
                    }
                }
                Rectangle { // outside the clip
                    x: 0
                    width: Math.max(0, Math.min(parent.width, strip.startX))
                    height: parent.height
                    color: Qt.alpha(cutter.glass.fill, 0.72)
                    visible: !!cutter.part
                }
                Rectangle {
                    x: Math.max(0, Math.min(parent.width, strip.endX))
                    width: parent.width - x
                    height: parent.height
                    color: Qt.alpha(cutter.glass.fill, 0.72)
                    visible: !!cutter.part
                }
                Repeater { // the other clips: a click on one makes it the current one
                    model: cutter.parts.length
                    Rectangle {
                        id: mark
                        required property int index
                        readonly property var part: cutter.parts[index] || {start: 0, end: 0}
                        readonly property real from: Math.max(0, (part.start - cutter.viewFrom) * strip.perSecond)
                        readonly property real to: Math.min(strip.width, (part.end - cutter.viewFrom) * strip.perSecond)
                        objectName: "cutMark-" + index
                        visible: index !== cutter.current && to > from
                        x: from
                        width: Math.max(4, to - from)
                        height: strip.height
                        radius: 6
                        color: "#33FFFFFF"
                        border.width: 2
                        border.color: "#FFFFFF"
                        Badge { visible: mark.width >= 24; anchors.centerIn: parent; value: mark.index + 1 }
                    }
                }
                Repeater { // whose wave it is
                    model: cutter.shownLanes
                    Rectangle {
                        required property var modelData
                        required property int index
                        x: 4
                        y: strip.pictures + 4 + index * 20 + 1
                        width: laneName.width + 10
                        height: 18
                        radius: 5
                        color: Qt.alpha(cutter.glass.fill, 0.75)
                        Label {
                            id: laneName
                            x: 5
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 160)
                            text: Format.trackName(parent.modelData, cutter.strings)
                            color: cutter.glass.text
                            textSize: Theme.tokens.type.caption
                            font.weight: Font.DemiBold
                        }
                    }
                }
                Repeater { // the frame's top and bottom
                    model: cutter.part ? [-4, strip.height] : []
                    Rectangle {
                        required property real modelData
                        x: Math.max(0, strip.startX)
                        y: modelData
                        width: Math.max(0, Math.min(strip.width, strip.endX) - x)
                        height: 4
                        color: Theme.accent
                    }
                }
                component Handle: Rectangle {
                    property bool isStart
                    property real edgeAt
                    objectName: isStart ? "cutHandleStart" : "cutHandleEnd"
                    visible: !!cutter.part && edgeAt > -1 && edgeAt < strip.width + 1
                    x: isStart ? edgeAt - width : edgeAt
                    y: -4
                    width: 22
                    height: strip.height + 8
                    color: Theme.accent
                    topLeftRadius: isStart ? 10 : 0
                    bottomLeftRadius: isStart ? 10 : 0
                    topRightRadius: isStart ? 0 : 10
                    bottomRightRadius: isStart ? 0 : 10
                    Rectangle { anchors.centerIn: parent; width: 4; height: 24; radius: 2; color: Theme.onAccent }
                }
                Handle { isStart: true; edgeAt: strip.startX }
                Handle { isStart: false; edgeAt: strip.endX }
                Playhead {
                    objectName: "cutPlayhead"
                    visible: cutter.at >= cutter.viewFrom && cutter.at <= cutter.viewTo
                    x: (cutter.at - cutter.viewFrom) * strip.perSecond - 1.5
                    y: -8
                    height: strip.height + 16
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.top
                        width: nowText.width + 14
                        height: 18
                        radius: 6
                        color: "#FFFFFF"
                        Label {
                            id: nowText
                            objectName: "cutNow"
                            anchors.centerIn: parent
                            text: Format.exact(cutter.at, cutter.strings)
                            color: "#111111"
                            textSize: Theme.tokens.type.small
                            font.weight: Font.DemiBold
                            font.features: {"tnum": 1}
                        }
                    }
                }
                MouseArea {
                    id: stripMouse
                    property real pressedOff: 0 // the pointer to the edge
                    property real fineX: 0
                    property real fineAt: 0
                    property string before
                    anchors.fill: parent
                    anchors.margins: -10
                    anchors.leftMargin: -34
                    anchors.rightMargin: -34
                    preventStealing: true
                    hoverEnabled: true
                    cursorShape: strip.edge !== "" || near(mouseX) !== "" ? Qt.SizeHorCursor : Qt.ArrowCursor
                    function inStrip(x) { return x - 34 }
                    function timeAt(x) { return cutter.viewFrom + inStrip(x) / strip.perSecond }
                    function near(x) {
                        if (!cutter.part) return ""
                        const toStart = Math.abs(inStrip(x) - (strip.startX - 11)), toEnd = Math.abs(inStrip(x) - (strip.endX + 11))
                        return Math.min(toStart, toEnd) > 22 ? "" : toStart < toEnd ? "start" : "end"
                    }
                    onPressed: mouse => {
                        cutter.act(() => {})
                        cutter.removed = ""
                        viewMove.stop()
                        strip.edge = near(mouse.x)
                        if (strip.edge === "") {
                            const time = timeAt(mouse.x), on = p => time >= p.start && time <= p.end
                            if (cutter.part && !on(cutter.part) && cutter.parts.some(on)) cutter.choose(cutter.parts.findIndex(on))
                            cutter.go(time)
                            return
                        }
                        before = cutter.snapshot()
                        pressedOff = cutter.part[strip.edge] - timeAt(mouse.x)
                        cutter.go(cutter.part[strip.edge])
                        still.restart()
                    }
                    onPositionChanged: mouse => {
                        if (!pressed) return
                        if (strip.edge === "") { cutter.go(timeAt(mouse.x)); return }
                        if (strip.fine) cutter.putEdge(strip.edge, fineAt + (mouse.x - fineX) / strip.width * 3)
                        else {
                            // At the strip's ends the recording's own: nobody hits the last frame by hand.
                            const x = inStrip(mouse.x)
                            cutter.putEdge(strip.edge, x < 8 && cutter.viewFrom <= 0 ? 0 : x > strip.width - 8 && cutter.viewTo >= cutter.duration ? cutter.duration
                                                       : timeAt(mouse.x) + pressedOff)
                            if (farther.running) still.stop()
                            else still.restart()
                        }
                    }
                    Timer { // an edge at the strip's border: the view opens up that way, so one drag reaches the recording's end
                        id: farther
                        readonly property real x: stripMouse.inStrip(stripMouse.mouseX)
                        readonly property bool left: x < 6 && cutter.viewFrom > 0
                        readonly property bool right: x > strip.width - 6 && cutter.viewTo < cutter.duration
                        running: stripMouse.pressed && strip.edge !== "" && !strip.fine && (left || right)
                        interval: 16
                        repeat: true
                        onTriggered: {
                            const step = (cutter.viewTo - cutter.viewFrom) * 0.02
                            if (left) cutter.viewFrom = Math.max(0, cutter.viewFrom - step)
                            else cutter.viewTo = Math.min(cutter.duration, cutter.viewTo + step)
                            cutter.putEdge(strip.edge, left ? cutter.viewFrom : cutter.viewTo)
                        }
                    }
                    function end() {
                        still.stop()
                        if (strip.edge !== "") {
                            strip.edge = ""
                            if (cutter.snapshot() !== before) {
                                cutter.touched = true
                                cutter.own = true
                                cutter.history = cutter.history.concat([before]).slice(-200)
                                cutter.undone = []
                                cutter.setParts(cutter.parts.slice(), cutter.part)
                                cutter.keep()
                            }
                            cutter.fit() // out of the close-up again
                            strip.fine = false
                        }
                    }
                    onReleased: end()
                    onCanceled: end()
                    onWheel: wheel => cutter.zoom(wheel.angleDelta.y > 0 ? 0.8 : 1.25, Math.min(cutter.viewTo, Math.max(cutter.viewFrom, timeAt(wheel.x))))
                    Timer { // the pointer rests on an edge: closer, frame by frame
                        id: still
                        interval: 500
                        onTriggered: {
                            strip.fine = true
                            stripMouse.fineX = stripMouse.mouseX
                            stripMouse.fineAt = cutter.part[strip.edge]
                            const place = Math.min(0.92, Math.max(0.08, (cutter.part[strip.edge] - cutter.viewFrom) / (cutter.viewTo - cutter.viewFrom)))
                            cutter.show(cutter.part[strip.edge] - 3 * place, cutter.part[strip.edge] + 3 * (1 - place))
                        }
                    }
                }
                Repeater { // the times along it, at round steps
                    id: ticks
                    readonly property real seen: cutter.viewTo - cutter.viewFrom
                    readonly property real step: [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200].find(t => t * strip.perSecond >= 84 * TextSize.scale) || 14400
                    readonly property int first: Math.ceil(cutter.viewFrom / step - 0.001)
                    model: cutter.viewTo > cutter.viewFrom ? Math.max(0, Math.floor(cutter.viewTo / step + 0.001) - first + 1) : 0
                    Label {
                        required property int index
                        readonly property real at: (ticks.first + index) * ticks.step
                        x: Math.min(strip.width - width, Math.max(0, (at - cutter.viewFrom) * strip.perSecond - width / 2))
                        y: strip.height + 7
                        // Not under the clip's tag.
                        visible: !grip.visible || x + width < grip.x - 4 || x > grip.x + grip.width + 4
                        text: Format.time(at)
                        color: cutter.glass.textMuted
                        textSize: Theme.tokens.type.caption
                        font.features: {"tnum": 1}
                    }
                }
                Rectangle { // the time under the pointer
                    objectName: "cutPointed"
                    readonly property real pointed: stripMouse.timeAt(stripMouse.mouseX)
                    visible: stripMouse.containsMouse && !stripMouse.pressed && stripMouse.near(stripMouse.mouseX) === "" && pointed >= cutter.viewFrom && pointed <= cutter.viewTo
                    x: stripMouse.inStrip(stripMouse.mouseX) - 0.5
                    y: 0
                    width: 1
                    height: strip.height
                    color: "#B3FFFFFF"
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 4
                        width: pointedText.width + 12
                        height: 18
                        radius: 6
                        color: "#CC000000"
                        Label { id: pointedText; anchors.centerIn: parent; text: Format.time(parent.parent.pointed); color: "#FFFFFF"; textSize: Theme.tokens.type.caption; font.weight: Font.DemiBold; font.features: {"tnum": 1} }
                    }
                }
                Rectangle { // what the choice under the pointer would make of it
                    objectName: "cutGhost"
                    readonly property real from: cutter.ghost ? Math.max(0, (cutter.ghost.start - cutter.viewFrom) * strip.perSecond) : 0
                    readonly property real to: cutter.ghost ? Math.min(strip.width, (cutter.ghost.end - cutter.viewFrom) * strip.perSecond) : 0
                    visible: !!cutter.ghost && to > from
                    x: from
                    y: -4
                    width: Math.max(4, to - from)
                    height: strip.height + 8
                    radius: 8
                    color: "#40FFFFFF"
                    border.width: 3
                    border.color: "#FFFFFF"
                }
                Rectangle { // the clip's own tag: how long it is, and the place to take hold of the whole of it
                    id: grip
                    objectName: "cutGrip"
                    readonly property real middle: (Math.max(0, strip.startX) + Math.min(strip.width, strip.endX)) / 2
                    visible: !!cutter.part && strip.endX > 0 && strip.startX < strip.width
                    x: Math.min(strip.width + 20 - width, Math.max(-20, middle - width / 2))
                    y: strip.height + 4
                    width: gripRow.width + 18
                    height: 22
                    bottomLeftRadius: 9
                    bottomRightRadius: 9
                    color: Theme.accent
                    Row {
                        id: gripRow
                        anchors.centerIn: parent
                        spacing: 4
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "drag_indicator"; size: 16; color: Theme.onAccent }
                        Label {
                            objectName: "cutLength"
                            anchors.verticalCenter: parent.verticalCenter
                            text: cutter.part ? Format.length(cutter.part.end - cutter.part.start, cutter.strings) : ""
                            color: Theme.onAccent
                            textSize: Theme.tokens.type.small
                            font.weight: Font.Bold
                            font.features: {"tnum": 1}
                        }
                    }
                    MouseArea {
                        id: gripMouse
                        property real pressedAt
                        property real from // the clip's start, before
                        property string before
                        anchors.fill: parent
                        anchors.margins: -8
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: cutter.moving ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                        onContainsMouseChanged: {
                            if (containsMouse && !pressed && cutter.part) cutter.ghost = {start: cutter.part.start, end: cutter.part.start, why: cutter.strings.cut_grip, by: this}
                            else if (cutter.ghost && cutter.ghost.by === this) cutter.ghost = null
                        }
                        onPressed: mouse => {
                            cutter.act(() => {})
                            pressedAt = mapToItem(strip, mouse.x, 0).x
                            before = cutter.snapshot()
                            from = cutter.part.start
                        }
                        onPositionChanged: mouse => {
                            if (!pressed) return
                            const far = mapToItem(strip, mouse.x, 0).x - pressedAt
                            if (!cutter.moving && Math.abs(far) < 4) return
                            cutter.moving = cutter.rough = true
                            const length = cutter.part.end - cutter.part.start
                            const start = Math.min(Math.max(0, from + far / strip.perSecond), cutter.duration - length)
                            const list = cutter.parts.slice()
                            list[cutter.current] = Object.assign({}, cutter.part, {start: start, end: start + length})
                            cutter.parts = list
                            cutter.go(start)
                        }
                        function end() {
                            if (!cutter.moving) return
                            cutter.moving = cutter.rough = false
                            cutter.own = cutter.touched = true
                            cutter.history = cutter.history.concat([before]).slice(-200)
                            cutter.undone = []
                            const at = cutter.part.start
                            cutter.setParts(cutter.parts.slice(), cutter.part)
                            cutter.keep()
                            cutter.go(at)
                            cutter.fit()
                        }
                        onReleased: end()
                        onCanceled: end()
                    }
                }
            }
            Item { width: 1; height: cutter.low ? 26 : 30 } // the grip hangs here

            Item { // only while the strip shows a part of it: where that is in the whole recording
                id: navigator
                objectName: "cutNavigator"
                visible: cutter.zoomed
                x: 20
                width: parent.width - 40
                height: 18
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 6; radius: 3; color: cutter.glass.track }
                Repeater {
                    model: cutter.parts
                    Rectangle {
                        required property var modelData
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        x: navigator.width * modelData.start / Math.max(0.001, cutter.duration)
                        width: Math.max(4, navigator.width * (modelData.end - modelData.start) / Math.max(0.001, cutter.duration))
                        height: 6
                        radius: 2
                        color: index === cutter.current ? Theme.accent : "#FFFFFF"
                    }
                }
                Rectangle { // what the strip shows
                    x: navigator.width * cutter.viewFrom / Math.max(0.001, cutter.duration)
                    width: Math.max(14, navigator.width * (cutter.viewTo - cutter.viewFrom) / Math.max(0.001, cutter.duration))
                    height: 14
                    radius: 7
                    color: "#26FFFFFF"
                    border.width: 2
                    border.color: cutter.glass.text
                }
                MouseArea {
                    anchors.fill: parent
                    preventStealing: true
                    function put(x) {
                        const seen = cutter.viewTo - cutter.viewFrom
                        viewMove.stop()
                        cutter.chosenView = seen
                        cutter.viewFrom = Math.min(Math.max(0, x / navigator.width * cutter.duration - seen / 2), cutter.duration - seen)
                        cutter.viewTo = cutter.viewFrom + seen
                    }
                    onPressed: mouse => { cutter.act(() => {}); put(mouse.x) }
                    onPositionChanged: mouse => { if (pressed) put(mouse.x) }
                }
            }
            Item { visible: navigator.visible; width: 1; height: 8 }

            component Act: Item { // sets one edge of the clip. Two lines: what it does, and the moment that is
                id: action
                property string edge
                property string text
                property string icon
                property string why
                property string key       // said only to those who have "Fine tuning" open
                property real target      // seconds
                property bool main: false // "here": the two that every clip needs
                readonly property bool there: !!cutter.part && !main && Math.abs(cutter.part[edge] - target) < cutter.frame / 2
                height: parent.height
                opacity: cutter.part ? 1 : 0.4
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.description: why
                Keys.onReturnPressed: cutter.edgeTo(edge, target)
                Rectangle {
                    anchors.fill: parent
                    radius: 14
                    color: action.main ? Qt.alpha(Theme.accent, 0.22) : cutter.glass.control
                    border.width: action.main ? 2 : action.there ? 1 : 0
                    border.color: Theme.accent
                }
                Rectangle { anchors.fill: parent; radius: 14; color: cutter.glass.control; opacity: actionMouse.containsMouse ? 1 : 0 }
                FocusRing { target: action; targetRadius: 14 }
                Row {
                    anchors.centerIn: parent
                    spacing: 10
                    Icon {
                        id: actionIcon
                        visible: action.width >= 150 * TextSize.scale
                        anchors.verticalCenter: parent.verticalCenter
                        name: action.there ? "check" : action.icon
                        size: 24
                        color: action.main || action.there ? Theme.accent : cutter.glass.text
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(Math.max(actionText.implicitWidth, actionTime.implicitWidth), action.width - 16 - (actionIcon.visible ? actionIcon.width + 10 : 0))
                        Label {
                            id: actionText
                            width: parent.width
                            horizontalAlignment: actionIcon.visible ? Text.AlignLeft : Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            maximumLineCount: actionTime.visible ? 1 : 2
                            text: action.text
                            color: cutter.glass.text
                            textSize: cutter.tight ? Theme.tokens.type.small : Theme.tokens.type.label
                            font.weight: Font.Bold
                        }
                        Label {
                            id: actionTime
                            visible: !cutter.low && action.width >= 110 * TextSize.scale
                            width: parent.width
                            horizontalAlignment: actionText.horizontalAlignment
                            text: action.main ? Format.exact(action.target, cutter.strings) : Format.time(action.target)
                            color: cutter.glass.textMuted
                            textSize: Theme.tokens.type.small
                            font.features: {"tnum": 1}
                        }
                    }
                }
                MouseArea {
                    id: actionMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: cutter.act(() => cutter.edgeTo(action.edge, action.target))
                    onContainsMouseChanged: {
                        if (containsMouse && cutter.part) cutter.ghost = Object.assign(cutter.placed(action.edge, action.target), {why: action.why + (cutter.fineOpen ? " (" + action.key + ")" : ""), by: this})
                        else if (cutter.ghost && cutter.ghost.by === this) cutter.ghost = null
                    }
                }
            }
            Row { // left to right as in time
                id: actions
                objectName: "cutActions"
                readonly property real middle: cutter.low ? 48 : 60
                readonly property real each: (width - middle - 4 * spacing) / 4
                readonly property real small: Math.max(cutter.tight ? 74 : 0, Math.min(each * 0.86, 230 * TextSize.scale))
                readonly property real big: Math.min((width - middle - 4 * spacing - 2 * small) / 2, 330 * TextSize.scale)
                anchors.horizontalCenter: parent.horizontalCenter
                leftPadding: Math.max(0, (width - middle - 4 * spacing - 2 * small - 2 * big) / 2)
                width: parent.width
                height: cutter.low ? 46 : 58
                spacing: cutter.tight ? 6 : 10
                Act { objectName: "startBegin"; width: actions.small; edge: "start"; text: cutter.strings.cut_act_begin; icon: "first_page"; target: 0; why: cutter.strings.cut_why_begin; key: "Shift+I" }
                Act { objectName: "startHere"; main: true; width: actions.big; edge: "start"; text: cutter.strings.cut_act_start; icon: "start"; target: cutter.at; why: cutter.strings.cut_why_start_line; key: "I" }
                IconButton {
                    objectName: "cutPlay"
                    anchors.verticalCenter: parent.verticalCenter
                    width: actions.middle
                    height: width
                    background: "#FFFFFF"
                    hoverColor: "#E6E3DF"
                    color: "#111111"
                    icon: cutter.playing ? "pause" : "play_arrow"
                    filled: true
                    iconSize: 34
                    tip: cutter.playing ? cutter.strings.pause : cutter.strings.cut_play
                    onClicked: cutter.act(cutter.togglePlay)
                }
                Act { objectName: "endHere"; main: true; width: actions.big; edge: "end"; text: cutter.strings.cut_act_end; icon: "keyboard_tab"; target: cutter.at; why: cutter.strings.cut_why_end_line; key: "O" }
                Act { objectName: "endFinish"; width: actions.small; edge: "end"; text: cutter.strings.cut_act_finish; icon: "last_page"; target: cutter.duration; why: cutter.strings.cut_why_end; key: "Shift+O" }
            }

            Item { visible: finePanel.visible; width: 1; height: 10 }
            Rectangle { // "Fine tuning"
                id: finePanel
                objectName: "cutFinePanel"
                visible: cutter.fineOpen
                width: parent.width
                height: (cutter.low ? 38 : fineFlow.height) + 16
                radius: 14
                color: cutter.glass.controlSubtle
                Flickable { // in a low window one row that goes on sideways, so the picture keeps its place
                    id: fineRow
                    x: 10
                    y: 8
                    width: parent.width - 20
                    height: parent.height - 16
                    contentWidth: cutter.low ? fineFlow.reach : width
                    contentHeight: height
                    clip: true
                    interactive: contentWidth > width
                    boundsBehavior: Flickable.StopAtBounds
                    Flow {
                        id: fineFlow
                        width: cutter.low ? 4000 : fineRow.width
                        readonly property real reach: childrenRect.width
                        spacing: 8
                        component EdgeTime: Row { // the exact time of an edge, and a frame either way
                            id: edgeBox
                            property string edge
                            property string name
                            visible: !!cutter.part
                            height: 38
                            spacing: 4
                            rightPadding: 10
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                rightPadding: 6
                                text: edgeBox.name
                                color: cutter.glass.textMuted
                            }
                            ToolButton {
                                objectName: edgeBox.edge + "Back"
                                height: parent.height
                                padding: 8
                                icon: "chevron_left"
                                text: cutter.roomy ? cutter.strings.cut_one_frame : ""
                                fontWeight: Font.Medium
                                Accessible.name: edgeBox.name + ": " + cutter.strings.action_frame_previous
                                onClicked: cutter.act(() => cutter.stepEdge(edgeBox.edge, -1))
                            }
                            Rectangle {
                                width: (cutter.duration >= 3600 ? 98 : 80) * TextSize.scale
                                height: parent.height
                                radius: 9
                                color: cutter.glass.control
                                border.width: time.activeFocus ? 2 : 1
                                border.color: time.activeFocus ? Theme.accent : cutter.glass.border
                                TextInput {
                                    id: time
                                    objectName: edgeBox.edge + "Time"
                                    readonly property string value: cutter.part ? Format.exact(cutter.part[edgeBox.edge], cutter.strings) : ""
                                    anchors.fill: parent
                                    horizontalAlignment: TextInput.AlignHCenter
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: cutter.glass.text
                                    selectionColor: Theme.accent
                                    selectedTextColor: Theme.onAccent
                                    selectByMouse: true
                                    activeFocusOnTab: true
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Math.round(Theme.tokens.type.label * TextSize.scale)
                                    font.weight: Font.DemiBold
                                    font.features: {"tnum": 1}
                                    Accessible.role: Accessible.EditableText
                                    Accessible.name: edgeBox.name
                                    property bool typed: false
                                    onValueChanged: if (!activeFocus) text = value
                                    Component.onCompleted: text = value
                                    onTextEdited: typed = true
                                    onActiveFocusChanged: {
                                        if (activeFocus) { cutter.popup = ""; selectAll(); return }
                                        const seconds = Format.seconds(text)
                                        if (typed && seconds < 0) cutter.window.showToast(cutter.strings.cut_bad_time.arg(Format.exact(47.5, cutter.strings)), 4000)
                                        else if (typed) { cutter.change(() => cutter.putEdge(edgeBox.edge, seconds)); cutter.touched = true; cutter.fit() }
                                        typed = false
                                        text = value
                                        deselect()
                                    }
                                    Keys.onReturnPressed: cutter.forceActiveFocus()
                                    Keys.onEnterPressed: cutter.forceActiveFocus()
                                }
                            }
                            ToolButton {
                                objectName: edgeBox.edge + "On"
                                height: parent.height
                                padding: 8
                                icon: "chevron_right"
                                iconAfter: true
                                text: cutter.roomy ? cutter.strings.cut_one_frame : ""
                                fontWeight: Font.Medium
                                Accessible.name: edgeBox.name + ": " + cutter.strings.action_frame_next
                                onClicked: cutter.act(() => cutter.stepEdge(edgeBox.edge, 1))
                            }
                        }
                        EdgeTime { edge: "start"; name: cutter.strings.cut_start }
                        EdgeTime { edge: "end"; name: cutter.strings.cut_end }
                        Row {
                            height: 38
                            spacing: 4
                            rightPadding: 10
                            Label { anchors.verticalCenter: parent.verticalCenter; rightPadding: 6; text: cutter.strings.cut_zoom; color: cutter.glass.textMuted }
                            ToolButton { objectName: "cutZoomOut"; icon: "remove"; padding: 9; opacity: cutter.zoomed ? 1 : 0.4; Accessible.name: cutter.strings.zoom_out; onClicked: cutter.act(() => cutter.zoom(2, (cutter.viewFrom + cutter.viewTo) / 2)) }
                            ToolButton { objectName: "cutZoomIn"; icon: "add"; padding: 9; Accessible.name: cutter.strings.zoom_in; onClicked: cutter.act(() => cutter.zoom(0.5, Math.min(cutter.viewTo, Math.max(cutter.viewFrom, cutter.at)))) }
                        }
                        ToolButton { // one click: all the sounds, or none of them. Only what is seen here, not what is saved.
                            objectName: "cutSounds"
                            visible: cutter.ui.tracks.length > 0
                            readonly property bool on: PlayerSettings.cut.waves
                            icon: "graphic_eq"
                            iconFilled: on
                            text: on ? cutter.strings.cut_sounds_hide : cutter.strings.cut_sounds_show
                            onClicked: cutter.act(() => PlayerSettings.setCut("waves", !on))
                        }
                        ToolButton {
                            id: lanesButton
                            objectName: "cutMore"
                            visible: PlayerSettings.cut.waves && cutter.ui.tracks.length > 1
                            icon: "expand_less"
                            iconAfter: true
                            text: cutter.strings.cut_lanes_pick
                            onClicked: {
                                const open = cutter.popup === "more"
                                cutter.act(() => cutter.popup = open ? "" : "more")
                            }
                        }
                        ToolButton {
                            objectName: "cutClear"
                            icon: "playlist_remove"
                            text: cutter.strings.cut_clear
                            opacity: cutter.parts.length > 0 ? 1 : 0.4
                            onClicked: if (cutter.parts.length > 0) cutter.act(cutter.removeAll)
                        }
                    }
                }
            }
        }
    }

    // --- menus
    component Menu: Rectangle {
        default property alias rows: menuColumn.data
        width: 280 * TextSize.scale
        height: menuColumn.height + 12
        radius: Theme.tokens.radius.lg
        color: cutter.raised
        border.width: 1
        border.color: cutter.glass.border
        MouseArea { anchors.fill: parent; onWheel: wheel => wheel.accepted = true }
        Column { id: menuColumn; x: 6; y: 6; width: parent.width - 12 }
    }
    component MenuRow: Item {
        id: menuRow
        property string icon
        property string text
        property bool box: false // a check box instead of the icon
        property bool on: false
        property string note // muted, at the end
        readonly property alias pointed: rowMouse.containsMouse
        signal clicked()
        width: parent ? parent.width : 0
        height: 42
        activeFocusOnTab: true
        Accessible.role: box ? Accessible.CheckBox : Accessible.MenuItem
        Accessible.name: text
        Accessible.checked: on
        Keys.onReturnPressed: clicked()
        Rectangle { anchors.fill: parent; radius: 10; color: cutter.glass.control; opacity: rowMouse.containsMouse ? 1 : 0 }
        FocusRing { target: menuRow; targetRadius: 10 }
        CheckMark { visible: menuRow.box; x: 12; anchors.verticalCenter: parent.verticalCenter; on: menuRow.on }
        Icon { visible: !menuRow.box; x: 12; anchors.verticalCenter: parent.verticalCenter; name: menuRow.icon; size: 21; color: cutter.glass.textMuted }
        Label {
            x: 44
            width: parent.width - 54 - (rowNote.visible ? rowNote.width + 8 : 0)
            anchors.verticalCenter: parent.verticalCenter
            text: menuRow.text
            color: cutter.glass.text
            font.weight: Font.DemiBold
        }
        Label {
            id: rowNote
            visible: text !== ""
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: menuRow.note
            color: cutter.glass.textMuted
            textSize: Theme.tokens.type.small
            font.features: {"tnum": 1}
        }
        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: menuRow.clicked() }
    }
    Menu { // what the keyboard does here
        objectName: "cutKeysMenu"
        width: Math.min(430 * TextSize.scale, cutter.width - 16)
        visible: cutter.popup === "keys"
        x: cutter.width - width - 16
        y: Math.max(cutter.videoTop + 4, dock.y + 10 - height - 4)
        Label { leftPadding: 12; height: 34; verticalAlignment: Text.AlignVCenter; text: cutter.strings.cut_keys; color: cutter.glass.text; font.weight: Font.Bold }
        Repeater {
            model: [[["Space"], "cut_key_play"], [["←", "→"], "cut_key_frame"], [["Shift ←", "Shift →"], "cut_key_second"], [["I", "O"], "cut_key_edges"], [["Home", "End"], "cut_key_ends"],
                    [["N"], "cut_add"], [["PgUp", "PgDn"], "cut_key_choose"], [["Del"], "cut_remove"], [["Ctrl Z", "Ctrl Y"], "cut_key_undo"], [["+", "-"], "cut_zoom"], [["Ctrl S"], "cut_save"]]
            Item {
                id: keyRow
                required property var modelData
                width: parent.width
                height: 28
                Row {
                    x: 12
                    spacing: 5
                    anchors.verticalCenter: parent.verticalCenter
                    Repeater {
                        model: keyRow.modelData[0]
                        Rectangle {
                            required property string modelData
                            width: Math.max(26, cap.width + 14)
                            height: 23
                            radius: 6
                            color: cutter.glass.control
                            border.width: 1
                            border.color: cutter.glass.border
                            Label { id: cap; anchors.centerIn: parent; text: parent.modelData; color: cutter.glass.text; textSize: Theme.tokens.type.small; font.weight: Font.DemiBold }
                        }
                    }
                }
                Label { x: parent.width * 0.42; width: parent.width - x - 10; anchors.verticalCenter: parent.verticalCenter; text: cutter.strings[keyRow.modelData[1]]; color: cutter.glass.text }
            }
        }
    }
    Menu {
        id: addMenu
        readonly property int seconds: PlayerSettings.cut.seconds
        objectName: "cutAddMenu"
        width: Math.min(400 * TextSize.scale, cutter.width - 16)
        visible: cutter.popup === "add"
        x: Math.min(16 + addButton.x, cutter.width - width - 8)
        y: dock.y + 10 - height - 4
        Label {
            leftPadding: 12
            height: 34
            verticalAlignment: Text.AlignVCenter
            text: cutter.strings.cut_add_ask
            color: cutter.glass.text
            font.weight: Font.Bold
        }
        Repeater { // the one "Add a clip" takes comes first, with a check
            model: [PlayerSettings.cut.place].concat(["here", "before", "first", "last"].filter(p => p !== PlayerSettings.cut.place))
            MenuRow { // where the new clip goes, seen on the whole recording before it is added
                id: place
                required property string modelData
                readonly property var range: cutter.shownAt(cutter.places[modelData])
                objectName: "cutAdd" + modelData[0].toUpperCase() + modelData.slice(1)
                icon: modelData === PlayerSettings.cut.place ? "check" : ({here: "my_location", before: "replay", first: "first_page", last: "last_page"})[modelData]
                text: cutter.strings["cut_add_" + modelData].arg(addMenu.seconds)
                note: Format.time(range.start) + " – " + Format.time(range.end)
                onPointedChanged: {
                    if (pointed) cutter.ghost = {start: range.start, end: range.end, why: cutter.strings.cut_add_ghost, by: this}
                    else if (cutter.ghost && cutter.ghost.by === this) cutter.ghost = null // not the next one's
                }
                onClicked: cutter.addAt(modelData)
            }
        }
        Item {
            width: parent.width
            height: 46
            Label { x: 12; anchors.verticalCenter: parent.verticalCenter; text: cutter.strings.cut_seconds; color: cutter.glass.textMuted }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                IconButton {
                    objectName: "cutShorter"
                    width: 34; height: 34; radius: 9
                    icon: "remove"; iconSize: 20
                    background: cutter.glass.control
                    tip: cutter.strings.cut_shorter
                    onClicked: PlayerSettings.setCut("seconds", addMenu.seconds - 5)
                }
                Label {
                    width: 56
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: cutter.strings.cut_s.arg(addMenu.seconds)
                    color: cutter.glass.text
                    font.weight: Font.Bold
                }
                IconButton {
                    objectName: "cutLonger"
                    width: 34; height: 34; radius: 9
                    icon: "add"; iconSize: 20
                    background: cutter.glass.control
                    tip: cutter.strings.cut_longer
                    onClicked: PlayerSettings.setCut("seconds", addMenu.seconds + 5)
                }
            }
        }
    }
    Menu {
        objectName: "cutMoreMenu"
        visible: cutter.popup === "more"
        x: Math.min(cutter.width - width - 16, Math.max(16, lanesButton.mapToItem(cutter, 0, 0).x + (cutter.popup === "more" ? 0 : 1)))
        y: cutter.height - finePanel.height - 10 - height - 6
        Label { // which of them, when they are shown and there is a choice
            visible: laneList.visible
            leftPadding: 12
            height: 30
            verticalAlignment: Text.AlignVCenter
            text: cutter.strings.cut_lanes
            color: cutter.glass.textMuted
            textSize: Theme.tokens.type.small
        }
        ListView {
            id: laneList
            objectName: "cutLanes"
            visible: PlayerSettings.cut.waves && cutter.ui.tracks.length > 1
            width: parent.width
            height: visible ? Math.min(contentHeight, Math.max(42, Math.min(5 * 42, dock.y - 60))) : 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: cutter.ui.tracks
            delegate: MenuRow {
                required property var modelData
                required property int index
                objectName: "cutLaneRow-" + index
                width: ListView.view.width
                box: true
                on: cutter.lanes.includes(modelData.id)
                text: Format.trackName(modelData, cutter.strings) + (SilenceCheck.silent.includes(modelData.id) ? " · " + cutter.strings.cut_silent : "")
                onClicked: cutter.lanes = on ? cutter.lanes.filter(id => id !== modelData.id) : cutter.lanes.concat([modelData.id]).slice(-4)
            }
        }
    }

    Rectangle { // taken off the list: undo right there
        objectName: "cutRemoved"
        visible: cutter.removed !== "" && cutter.popup === ""
        anchors.horizontalCenter: parent.horizontalCenter
        y: dock.y - height - 12
        width: removedRow.width + 24
        height: 48
        radius: 12
        color: cutter.raised
        border.width: 1
        border.color: cutter.glass.border
        Row {
            id: removedRow
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            Label { anchors.verticalCenter: parent.verticalCenter; text: cutter.removed; color: cutter.glass.text }
            TextButton { objectName: "cutRemovedUndo"; text: cutter.strings.cut_undo; onClicked: cutter.act(cutter.undo) }
        }
        Timer { running: parent.visible; interval: 8000; onTriggered: cutter.removed = "" }
    }

    CutRender {
        id: render
        anchors.fill: parent
        anchors.topMargin: cutter.ui.fullScreen ? 0 : 40
        visible: cutter.rendering
        cut: cutter
    }

    Rectangle { // leaving with clips nobody saved
        id: question
        objectName: "cutLeaveQuestion"
        visible: !!cutter.leaving
        z: 5
        anchors.fill: parent
        color: Qt.alpha(cutter.glass.fill, 0.78)
        onVisibleChanged: if (visible) stayButton.forceActiveFocus(); else cutter.forceActiveFocus()
        MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: wheel => wheel.accepted = true }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(520 * TextSize.scale, parent.width - 24)
            height: questionColumn.height + 44
            radius: Theme.tokens.radius.xl
            color: Qt.tint(cutter.glass.fill, Qt.alpha(cutter.glass.text, 0.05))
            border.width: 1
            border.color: cutter.glass.border
            Column {
                id: questionColumn
                x: 22
                y: 22
                width: parent.width - 44
                spacing: 12
                Label { width: parent.width; wrapMode: Text.WordWrap; text: cutter.strings.cut_leave_title; color: cutter.glass.text; textSize: Theme.tokens.type.heading; font.weight: Font.Bold }
                Label { width: parent.width; wrapMode: Text.WordWrap; text: cutter.strings.cut_leave_note; color: cutter.glass.textMuted }
                Flow {
                    width: parent.width
                    topPadding: 8
                    spacing: 8
                    layoutDirection: Qt.RightToLeft
                    TextButton { objectName: "cutLeaveSave"; implicitHeight: 40; style: "primary"; text: cutter.strings.cut_save; onClicked: { cutter.leaving = null; cutter.openRender() } }
                    TextButton { id: stayButton; objectName: "cutLeaveStay"; implicitHeight: 40; text: cutter.strings.cut_leave_stay; onClicked: cutter.leaving = null }
                    TextButton { objectName: "cutLeaveGo"; implicitHeight: 40; style: "plain"; text: cutter.strings.cut_leave_go; onClicked: { const then = cutter.leaving; cutter.leaving = null; then() } }
                }
            }
        }
    }
}
