import QtQuick
import EchoPlay
import "Format.js" as Format

// Taking clips out of the playing recording. Below the picture: the marked clips, the one being set up close (its edges are
// dragged; holding one still zooms in to single frames), the whole recording (a clip dragged there moves as a whole), and two
// boxes: where the clip starts, where it ends. Each holds every way to set that edge: the recording's own beginning or end, the
// white line, the typed time, single frames. Pointing at one shows what it would do before it is done. "Render settings" opens
// CutRender. Nothing here touches the recording, and every change is kept in CutMarks: there is nothing to save or lose.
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
    property var ghost: null     // {start, end, why}: what the choice under the pointer would do
    property bool moving: false  // the whole clip is being dragged
    property real viewFrom: 0    // what the close strip shows
    property real viewTo: 1
    property bool reordered: false // the clip just added is not the last one: its number may surprise
    property bool touched: false // an edge was moved: the hint has done its work
    property var lanes: ui.tracks.slice(0, 4).map(t => t.id) // the sounds with a wave, four at most
    readonly property var shownLanes: PlayerSettings.cut.waves ? ui.tracks.filter(t => lanes.includes(t.id)) : []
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
        removed = ""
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
    function addHere() { const half = PlayerSettings.cut.seconds / 2; add(at - half, at + half) }
    function edited(edge, seconds) { // a new part object: undo keeps the old one
        const p = Object.assign({}, part)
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
        const p = Object.assign({}, part), length = p.end - p.start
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
    property real wantedAt: -1
    property bool rough: false // while the whole recording is dragged through: the nearest key frame, at once
    function go(seconds) {
        if (playing) stopPlaying()
        at = Math.min(Math.max(0, seconds), duration)
        wantedAt = at
        if (!seekRuns.running) sendSeek()
    }
    function sendSeek() {
        if (wantedAt < 0) return
        // At the very end there is no frame to show: the last one.
        mpv.command(["seek", Math.min(wantedAt, Math.max(0, duration - frame)), rough ? "absolute+keyframes" : "absolute+exact"])
        wantedAt = -1
        seekRuns.restart()
    }
    Timer { id: seekRuns; interval: 700; onTriggered: cutter.sendSeek() } // no answer: go on
    Connections {
        target: cutter.mpv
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
        outside = !!part && (at < part.start - 0.001 || at > part.end)
        playing = true
        mpv.setProperty("pause", false)
    }
    Timer {
        running: cutter.playing
        interval: 30
        repeat: true
        onTriggered: {
            if (seekRuns.running) return // still where it was before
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
    function fit() {
        if (!part) { show(0, duration); return }
        const length = Math.min(duration, Math.max(4, (part.end - part.start) * 1.4))
        const from = Math.min(Math.max(0, (part.start + part.end - length) / 2), duration - length)
        show(from, from + length)
    }
    ParallelAnimation {
        id: viewMove
        NumberAnimation { id: fromMove; target: cutter; property: "viewFrom"; duration: 240; easing.type: Easing.OutCubic }
        NumberAnimation { id: toMove; target: cutter; property: "viewTo"; duration: 240; easing.type: Easing.OutCubic }
    }

    // --- opening and leaving
    property bool wasPaused: true
    property var loop: [] // the A-B loop's ends, given back when this closes
    property var trackOff: [] // the tracks left out of the clips: for this visit only, so none goes missing unnoticed later
    Component.onCompleted: {
        wasPaused = ui.paused
        loop = [ui.loopA, ui.loopB]
        mpv.observeProperty("eof-reached")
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
            current = Math.max(0, here)
        } else {
            own = false
            setParts([{start: Math.max(0, at - 5), end: Math.min(duration, at + 5), name: ""}], null)
            go(at) // the moment they came for stays in sight
        }
        viewFrom = 0
        viewTo = duration
        fit()
        forceActiveFocus()
    }
    Component.onDestruction: {
        for (const name of ["keep-open", "loop-file"]) if (window.appliedOptions[name] !== undefined) mpv.setProperty(name, window.appliedOptions[name])
        if ((mpv.observed("path") || "") === ui.cutPath) ["ab-loop-a", "ab-loop-b"].forEach((name, i) => { if (loop[i] >= 0) mpv.setProperty(name, String(loop[i])) })
        if (!wasPaused) mpv.setProperty("pause", false)
    }
    function leave() {
        if (own && parts.length > 0 && savedAs !== ranges()) window.showToast(strings.cut_kept, 4000)
        ui.cutOpen = false
    }
    // The top thing closes first.
    function closeTop() {
        if (CutSaver.state === "saving") return
        if (popup !== "") popup = ""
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
    component Key: Shortcut { context: Qt.ApplicationShortcut; enabled: !cutter.rendering }
    Key { sequence: "Space"; onActivated: cutter.togglePlay() }
    Key { sequence: "Left"; onActivated: cutter.go(cutter.at - cutter.frame) }
    Key { sequence: "Right"; onActivated: cutter.go(cutter.at + cutter.frame) }
    Key { sequence: "Shift+Left"; onActivated: cutter.go(cutter.at - 1) }
    Key { sequence: "Shift+Right"; onActivated: cutter.go(cutter.at + 1) }
    Key { sequence: "I"; onActivated: cutter.edgeTo("start", cutter.at) }
    Key { sequence: "Shift+I"; onActivated: cutter.edgeTo("start", 0) }
    Key { sequence: "O"; onActivated: cutter.edgeTo("end", cutter.at) }
    Key { sequence: "Shift+O"; onActivated: cutter.edgeTo("end", cutter.duration) }
    Key { sequence: "N"; onActivated: cutter.addHere() }
    Key { sequence: "Delete"; onActivated: cutter.remove() }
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
            text: cutter.strings.cut_render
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
                    width: Math.min(contentWidth, tools.x - addButton.width - 8)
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
                        Accessible.name: cutter.strings.cut_clip_n.arg(index + 1) + ", " + tabTime.text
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
                    x: tabList.width + (tabList.count > 0 ? 4 : 0)
                    style: "plain"
                    icon: "add"
                    text: cutter.tight ? "" : cutter.strings.cut_add
                    Accessible.name: cutter.strings.cut_add
                    onClicked: {
                        const open = cutter.popup === "add"
                        cutter.act(() => cutter.popup = open ? "" : "add")
                    }
                }
                Row { // what the strip shows, or what to do next
                    id: hint
                    readonly property real room: tools.x - addButton.x - addButton.width
                    visible: hintText.text !== "" && width < room - 16
                    x: Math.max(addButton.x + addButton.width + 8, Math.min(tools.x - width - 8, (parent.width - width) / 2))
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Icon {
                        visible: name !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        name: cutter.ghost ? "" : strip.fine ? "zoom_in" : cutter.moving || cutter.part && !cutter.touched ? "swipe" : ""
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
                              : cutter.reordered ? cutter.strings.cut_hint_order
                              : strip.fine ? cutter.strings.cut_hint_fine
                              : strip.edge !== "" ? cutter.strings.cut_hint_hold
                              : cutter.ui.hasVideo && !filmFrames.ready ? cutter.strings.cut_hint_loading
                              : !cutter.touched ? cutter.strings.cut_hint_drag : cutter.strings.cut_hint_close.arg(cutter.current + 1)
                        color: cutter.ghost ? cutter.glass.text : cutter.glass.textMuted
                    }
                }
                Row {
                    id: tools
                    anchors.right: parent.right
                    ToolButton { // one click: all the sounds, or none of them. Only what is seen here, not what is saved.
                        objectName: "cutSounds"
                        visible: cutter.ui.tracks.length > 0
                        readonly property bool on: PlayerSettings.cut.waves
                        style: on ? "control" : "plain"
                        icon: "graphic_eq"
                        iconFilled: on
                        text: cutter.roomy ? (on ? cutter.strings.cut_sounds_hide : cutter.strings.cut_sounds_show) : ""
                        Accessible.name: on ? cutter.strings.cut_sounds_hide : cutter.strings.cut_sounds_show
                        onClicked: cutter.act(() => PlayerSettings.setCut("waves", !on))
                    }
                    IconButton {
                        objectName: "cutUndo"
                        width: 38
                        height: 38
                        icon: "undo"
                        iconSize: 22
                        enabledLook: cutter.history.length > 0
                        tip: cutter.strings.cut_undo
                        onClicked: cutter.act(cutter.undo)
                    }
                    IconButton {
                        objectName: "cutRedo"
                        width: 38
                        height: 38
                        icon: "redo"
                        iconSize: 22
                        enabledLook: cutter.undone.length > 0
                        tip: cutter.strings.cut_redo
                        onClicked: cutter.act(cutter.redo)
                    }
                    IconButton {
                        objectName: "cutMore"
                        width: 38
                        height: 38
                        icon: "more_horiz"
                        iconSize: 22
                        tip: cutter.strings.cut_more
                        onClicked: {
                            const open = cutter.popup === "more"
                            cutter.act(() => cutter.popup = open ? "" : "more")
                        }
                    }
                }
            }

            Item { width: 1; height: cutter.low ? 20 : 30 } // the playhead's time stands here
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
                    width: 20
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
                        const toStart = Math.abs(inStrip(x) - (strip.startX - 10)), toEnd = Math.abs(inStrip(x) - (strip.endX + 10))
                        return Math.min(toStart, toEnd) > 22 ? "" : toStart < toEnd ? "start" : "end"
                    }
                    onPressed: mouse => {
                        cutter.act(() => {})
                        cutter.removed = ""
                        viewMove.stop()
                        strip.edge = near(mouse.x)
                        if (strip.edge === "") { cutter.go(timeAt(mouse.x)); return }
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
                            cutter.putEdge(strip.edge, timeAt(mouse.x) + pressedOff)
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
                            strip.fine = false
                            if (cutter.snapshot() !== before) {
                                cutter.touched = true
                                cutter.own = true
                                cutter.history = cutter.history.concat([before]).slice(-200)
                                cutter.undone = []
                                cutter.setParts(cutter.parts.slice(), cutter.part)
                                cutter.keep()
                            }
                            cutter.fit()
                        }
                    }
                    onReleased: end()
                    onCanceled: end()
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
            }
            Canvas { // which stretch of the whole recording that is
                id: funnel
                visible: !cutter.low
                x: 20
                width: parent.width - 40
                height: 22
                property real from: cutter.viewFrom / Math.max(0.001, cutter.duration) * width
                property real to: cutter.viewTo / Math.max(0.001, cutter.duration) * width
                onFromChanged: requestPaint()
                onToChanged: requestPaint()
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    g.fillStyle = Qt.alpha(Theme.accent, 0.42)
                    g.beginPath()
                    g.moveTo(0, 5)
                    g.lineTo(width, 5)
                    g.lineTo(to, height - 2)
                    g.lineTo(from, height - 2)
                    g.fill()
                }
            }
            Item { visible: cutter.low; width: 1; height: 14 }
            Item { // the whole recording
                id: map
                objectName: "cutMap"
                x: 20
                width: parent.width - 40
                height: 24
                FilmStrip {
                    anchors.fill: parent
                    opacity: 0.62
                    frames: filmFrames
                    from: 0
                    to: Math.max(0.001, cutter.duration)
                    rank: 1
                }
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    preventStealing: true
                    function end() { // now the exact frame
                        cutter.rough = false
                        cutter.go(cutter.at)
                    }
                    onReleased: end()
                    onCanceled: end()
                    onPressed: mouse => { cutter.act(() => {}); cutter.rough = true; cutter.go((mouse.x - 4) / map.width * cutter.duration) }
                    onPositionChanged: mouse => { if (pressed) cutter.go((mouse.x - 4) / map.width * cutter.duration) }
                }
                Repeater {
                    model: cutter.parts.length
                    Rectangle {
                        id: mark
                        required property int index
                        readonly property var part: cutter.parts[index] || {start: 0, end: 0}
                        readonly property bool chosen: index === cutter.current
                        objectName: "cutMark-" + index
                        z: chosen ? 1 : 0
                        x: Math.min(map.width - width, map.width * part.start / Math.max(0.001, cutter.duration))
                        y: -2
                        width: Math.max(24, map.width * (part.end - part.start) / Math.max(0.001, cutter.duration))
                        height: 28
                        radius: 6
                        color: chosen ? Qt.alpha(Theme.accent, 0.30) : "#40000000"
                        border.width: 2
                        border.color: chosen ? Theme.accent : "#FFFFFF"
                        Badge { anchors.centerIn: parent; value: mark.index + 1; lit: mark.chosen; scale: 0.9 }
                        MouseArea { // a click chooses it, a drag moves it as it is
                            property real pressedAt
                            property real from // its start, before
                            property string before
                            anchors.fill: parent
                            anchors.topMargin: -8 // easier to catch than it looks
                            anchors.bottomMargin: -8
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: cutter.moving ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            onPressed: mouse => {
                                cutter.act(() => cutter.choose(mark.index))
                                pressedAt = mapToItem(map, mouse.x, 0).x
                                before = cutter.snapshot()
                                from = cutter.part.start
                            }
                            onPositionChanged: mouse => {
                                if (!pressed) return
                                const far = mapToItem(map, mouse.x, 0).x - pressedAt
                                if (!cutter.moving && Math.abs(far) < 4) return
                                cutter.moving = cutter.rough = true
                                const length = cutter.part.end - cutter.part.start
                                const start = Math.min(Math.max(0, from + far / map.width * cutter.duration), cutter.duration - length)
                                const list = cutter.parts.slice()
                                list[cutter.current] = Object.assign({}, cutter.part, {start: start, end: start + length})
                                cutter.parts = list
                                const seen = cutter.viewTo - cutter.viewFrom // the strip above goes along
                                viewMove.stop()
                                cutter.viewFrom = Math.min(Math.max(0, start + length / 2 - seen / 2), cutter.duration - seen)
                                cutter.viewTo = cutter.viewFrom + seen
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
                Rectangle { // what the choice under the pointer would make of it
                    objectName: "cutGhost"
                    visible: !!cutter.ghost
                    z: 2
                    x: cutter.ghost ? Math.min(map.width - width, map.width * cutter.ghost.start / Math.max(0.001, cutter.duration)) : 0
                    y: -5
                    width: cutter.ghost ? Math.max(6, map.width * (cutter.ghost.end - cutter.ghost.start) / Math.max(0.001, cutter.duration)) : 0
                    height: 34
                    radius: 7
                    color: "#4DFFFFFF"
                    border.width: 2
                    border.color: "#FFFFFF"
                }
                Playhead {
                    z: 2
                    x: map.width * cutter.at / Math.max(0.001, cutter.duration) - 1.5
                    y: -4
                    height: 32
                }
            }
            Item {
                visible: !cutter.low
                x: 20
                width: parent.width - 40
                height: 20
                component Caption: Label { y: 5; color: cutter.glass.textMuted; textSize: Theme.tokens.type.small }
                Caption { text: cutter.strings.cut_to_begin + "  0:00" }
                Caption { anchors.horizontalCenter: parent.horizontalCenter; text: cutter.width >= 900 * TextSize.scale ? cutter.strings.cut_whole_long : cutter.strings.cut_whole }
                Caption { anchors.right: parent.right; text: cutter.strings.cut_to_end + "  " + Format.time(cutter.duration) }
            }
            Item { width: 1; height: 8 }

            component EdgeChoice: Item { // one place this edge can go to
                id: choice
                property string edge
                property string text
                property string brief: text // where the whole of it does not fit
                property string icon
                property string why       // one sentence, up in the hint's place while the pointer is here
                property real target      // seconds
                property bool fixed: true // the recording's own beginning or end, not the line, which is wherever it is
                readonly property bool there: !!cutter.part && Math.abs(cutter.part[edge] - target) < cutter.frame / 2
                width: (parent.width - parent.spacing) / 2
                height: parent.height
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: (edge === "start" ? cutter.strings.cut_start_ask : cutter.strings.cut_end_ask) + " " + text
                Accessible.description: why
                Keys.onReturnPressed: cutter.edgeTo(edge, target)
                Rectangle {
                    anchors.fill: parent
                    radius: 9
                    color: choice.fixed && choice.there ? Qt.alpha(Theme.accent, 0.20) : cutter.glass.control
                    border.width: choice.fixed && choice.there ? 1 : 0
                    border.color: Theme.accent
                }
                Rectangle { anchors.fill: parent; radius: 9; color: cutter.glass.control; opacity: choiceMouse.containsMouse ? 1 : 0 }
                FocusRing { target: choice; targetRadius: 9 }
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Icon {
                        id: choiceIcon
                        visible: choice.fixed && choice.width >= 130 * TextSize.scale
                        anchors.verticalCenter: parent.verticalCenter
                        name: choice.there ? "check" : choice.icon
                        size: 18
                        color: choice.there ? Theme.accent : cutter.glass.text
                    }
                    Rectangle { visible: !choice.fixed; anchors.verticalCenter: parent.verticalCenter; width: 3; height: 16; radius: 1.5; color: "#FFFFFF" } // the line itself
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, choice.width - (choiceIcon.visible ? choiceIcon.width + 6 : choice.fixed ? 0 : 9) - (choiceTime.visible ? choiceTime.width + 6 : 0) - 14)
                        text: choice.width < 130 * TextSize.scale ? choice.brief : choice.text
                        color: cutter.glass.text
                        textSize: cutter.tight ? Theme.tokens.type.small : Theme.tokens.type.body
                        font.weight: Font.DemiBold
                    }
                    Label {
                        id: choiceTime
                        visible: choice.width >= 190 * TextSize.scale
                        anchors.verticalCenter: parent.verticalCenter
                        text: Format.exact(choice.target, cutter.strings)
                        color: cutter.glass.textMuted
                        textSize: Theme.tokens.type.small
                        font.features: {"tnum": 1}
                    }
                }
                MouseArea {
                    id: choiceMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: cutter.act(() => cutter.edgeTo(choice.edge, choice.target))
                    onContainsMouseChanged: {
                        if (containsMouse && cutter.part) cutter.ghost = Object.assign(cutter.placed(choice.edge, choice.target), {why: choice.why})
                        else cutter.ghost = null
                    }
                }
            }
            component Edge: Rectangle { // everything that sets one edge
                id: edgeBox
                property string edge
                property string ask  // "Where does the clip start?"
                property string name // "Start"
                default property alias choices: choiceRow.data
                readonly property real gap: cutter.low ? 6 : 8
                readonly property real rowHeight: cutter.low ? 32 : 36
                readonly property bool words: width >= 520 * TextSize.scale // "1 frame" on the buttons
                visible: !!cutter.part
                height: (choiceRow.visible ? 2 * rowHeight + 6 : rowHeight) + 2 * gap
                radius: 14
                color: cutter.glass.controlSubtle
                Label {
                    x: 12
                    y: edgeBox.gap
                    width: edgeTools.x - x - 8
                    height: edgeBox.rowHeight
                    verticalAlignment: Text.AlignVCenter
                    text: edgeBox.width >= 400 * TextSize.scale ? edgeBox.ask : edgeBox.name
                    color: cutter.glass.text
                    textSize: edgeBox.width >= 400 * TextSize.scale ? Theme.tokens.type.body : Theme.tokens.type.small
                    font.weight: Font.DemiBold
                }
                Row {
                    id: edgeTools
                    anchors.right: parent.right
                    anchors.rightMargin: edgeBox.gap
                    y: edgeBox.gap
                    height: edgeBox.rowHeight
                    spacing: 4
                    ToolButton {
                        objectName: edgeBox.edge + "Back"
                        visible: edgeBox.width >= 300 * TextSize.scale
                        height: parent.height
                        padding: 8
                        icon: "chevron_left"
                        text: edgeBox.words ? cutter.strings.cut_one_frame : ""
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
                        visible: edgeBox.width >= 300 * TextSize.scale
                        height: parent.height
                        padding: 8
                        icon: "chevron_right"
                        iconAfter: true
                        text: edgeBox.words ? cutter.strings.cut_one_frame : ""
                        fontWeight: Font.Medium
                        Accessible.name: edgeBox.name + ": " + cutter.strings.action_frame_next
                        onClicked: cutter.act(() => cutter.stepEdge(edgeBox.edge, 1))
                    }
                }
                Row {
                    id: choiceRow
                    visible: !cutter.tiny
                    x: edgeBox.gap
                    y: edgeBox.gap + edgeBox.rowHeight + 6
                    width: parent.width - 2 * edgeBox.gap
                    height: edgeBox.rowHeight
                    spacing: 6
                }
            }
            Item {
                id: edges
                readonly property real middle: (cutter.tight ? 52 : 76) * Math.max(1, TextSize.scale)
                width: parent.width
                height: startBox.height
                Edge {
                    id: startBox
                    objectName: "cutStartBox"
                    width: (parent.width - edges.middle) / 2
                    edge: "start"
                    ask: cutter.strings.cut_start_ask
                    name: cutter.strings.cut_start
                    EdgeChoice { objectName: "startBegin"; edge: "start"; text: cutter.strings.cut_to_begin; brief: cutter.strings.cut_to_begin_brief; icon: "first_page"; target: 0; why: cutter.strings.cut_why_begin }
                    EdgeChoice { objectName: "startHere"; edge: "start"; text: cutter.strings.cut_to_line; fixed: false; target: cutter.at; why: cutter.strings.cut_why_start_line }
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 3
                    IconButton {
                        objectName: "cutPlay"
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: cutter.low ? 40 : 50
                        height: width
                        background: "#FFFFFF"
                        hoverColor: "#E6E3DF"
                        color: "#111111"
                        icon: cutter.playing ? "pause" : "play_arrow"
                        filled: true
                        iconSize: 32
                        tip: cutter.playing ? cutter.strings.pause : cutter.strings.cut_play
                        onClicked: cutter.act(cutter.togglePlay)
                    }
                    Label { // how long the clip is: between its start and its end, as here
                        objectName: "cutLength"
                        visible: !!cutter.part && !cutter.tiny
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: cutter.part ? Format.length(cutter.part.end - cutter.part.start, cutter.strings) : ""
                        color: cutter.glass.text
                        textSize: Theme.tokens.type.small
                        font.weight: Font.DemiBold
                        font.features: {"tnum": 1}
                    }
                }
                Edge {
                    objectName: "cutEndBox"
                    anchors.right: parent.right
                    width: startBox.width
                    edge: "end"
                    ask: cutter.strings.cut_end_ask
                    name: cutter.strings.cut_end
                    EdgeChoice { objectName: "endHere"; edge: "end"; text: cutter.strings.cut_to_line; fixed: false; target: cutter.at; why: cutter.strings.cut_why_end_line }
                    EdgeChoice { objectName: "endFinish"; edge: "end"; text: cutter.strings.cut_to_end; brief: cutter.strings.cut_to_end_brief; icon: "last_page"; target: cutter.duration; why: cutter.strings.cut_why_end }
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
        component AddRow: MenuRow { // where the new clip goes, seen on the whole recording before it is added
            property real from
            property real to
            readonly property real start: Math.min(Math.max(0, from), Math.max(0, cutter.duration - 0.2))
            readonly property real end: Math.min(cutter.duration, Math.max(to, start + 0.2))
            note: Format.time(start) + " – " + Format.time(end)
            onPointedChanged: cutter.ghost = pointed ? {start: start, end: end, why: cutter.strings.cut_add_ghost} : null
            onClicked: cutter.act(() => cutter.add(from, to))
        }
        AddRow { objectName: "cutAddFirst"; icon: "first_page"; text: cutter.strings.cut_add_first.arg(addMenu.seconds); from: 0; to: addMenu.seconds }
        AddRow { objectName: "cutAddBefore"; icon: "replay"; text: cutter.strings.cut_add_before.arg(addMenu.seconds); from: cutter.at - addMenu.seconds; to: cutter.at }
        AddRow { objectName: "cutAddHere"; icon: "my_location"; text: cutter.strings.cut_add_here.arg(addMenu.seconds); from: cutter.at - addMenu.seconds / 2; to: cutter.at + addMenu.seconds / 2 }
        AddRow { objectName: "cutAddLast"; icon: "last_page"; text: cutter.strings.cut_add_last.arg(addMenu.seconds); from: cutter.duration - addMenu.seconds; to: cutter.duration }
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
        x: cutter.width - width - 16
        y: dock.y + 10 - height - 4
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
            height: visible ? Math.min(contentHeight, Math.max(42, Math.min(5 * 42, dock.y - 176))) : 0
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
        MenuRow {
            objectName: "cutClear"
            icon: "playlist_remove"
            text: cutter.strings.cut_clear
            opacity: cutter.parts.length > 0 ? 1 : 0.4
            onClicked: if (cutter.parts.length > 0) cutter.act(cutter.removeAll)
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
}
