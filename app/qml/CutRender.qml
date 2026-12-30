import QtQuick
import EchoPlay
import "Format.js" as Format

// "Render settings" over the cut screen, then the save itself (CutSaver): how far it is, why it failed and what to do about
// it, or the finished clips. The marks and the choices stay whatever happens, so trying again is one click.
Item {
    id: render

    required property var cut // CutScreen
    readonly property var glass: Theme.tokens.glass
    readonly property var strings: I18n.strings
    readonly property var ui: cut.ui
    // Marked, saved, marked again: only what is new is written, or every save would make the old clips once more.
    readonly property var fresh: cut.parts.filter(p => !p.saved)
    readonly property bool some: fresh.length > 0 && fresh.length < cut.parts.length
    property bool again: false // the saved ones too
    readonly property var parts: some && !again ? fresh : cut.parts
    readonly property string phase: CutSaver.state // "idle": the settings
    readonly property var choice: PlayerSettings.cut
    readonly property bool wide: width >= 860

    // --- what will be written
    readonly property var tracks: ui.tracks
    readonly property var kept: tracks.filter(t => !cut.trackOff.includes(t.id))
    readonly property bool join: choice.join && parts.length > 1
    readonly property int limit: CutSaver.canShrink && ui.hasVideo ? choice.limit : 0 // MB each video must fit in, 0: as recorded
    readonly property real upright: limit > 0 && choice.upright && preview.wide ? cut.slice : -1 // CutSaver's
    // "raw": as recorded, the sounds apart. "sound": the picture as recorded, the sounds as one, worked on. "share": small enough
    // for a limit, one sound, as such places play only the first.
    readonly property string goal: limit > 0 ? "share" : choice.mixed ? "sound" : "raw"
    function choose(goal) {
        if (limit > 0) lastLimit = limit
        PlayerSettings.setCut("mixed", goal === "sound")
        PlayerSettings.setCut("limit", goal === "share" ? lastLimit : 0)
    }
    property int lastLimit: 10
    readonly property real longest: join ? seconds : Math.max(...parts.map(p => p.end - p.start), 0)
    readonly property bool tooLong: limit > 0 && longest > CutSaver.longest(limit * 1e6)
    function level(track) { const own = cut.levels[track.id]; return own !== undefined ? own : kept.length > 1 ? track.gain : 1 } // alone: as recorded
    function levels() { const all = {}; for (const t of kept) all[t.id] = level(t); return all }
    function setLevel(id, value) { const all = Object.assign({}, cut.levels); all[id] = value; cut.levels = all }
    readonly property int files: join ? 1 : parts.length
    readonly property real seconds: parts.reduce((sum, p) => sum + p.end - p.start, 0)
    readonly property string type: limit > 0 ? ".mp4" : CutSaver.typeFor(ui.cutPath)
    readonly property string beside: ui.cutPath.replace(/\\/g, "/").replace(/\/[^\/]*$/, "/").replace(/(.)\/$/, "$1").replace(/^([A-Za-z]:)$/, "$1/")
    readonly property string folder: folderOf(choice.folder)
    readonly property real perSecond: CutSaver.fileSize(ui.cutPath) / Math.max(0.1, ui.duration)
    readonly property real size: seconds * perSecond
    // While it writes there are two copies of it for a moment.
    readonly property real room: size * 2.1 + 50e6
    // Unknown until the first answer: nothing can start, and nothing is said about it.
    readonly property var disk: CutSaver.folders[folder] || {ok: false, free: 0, names: [], given: [], unknown: true}
    property int typing: 0 // raised with every letter of a name
    readonly property var problems: typing >= 0 ? parts.slice(0, files).map(p => CutSaver.nameProblem(p.name)) : []
    readonly property bool ready: !tooLong && disk.ok && disk.free > room && problems.every(p => p === "") && !nothing
    readonly property bool nothing: !ui.hasVideo && kept.length === 0 // a song with no sound chosen
    property bool choosing: false // the folder menu
    property var gone: ({}) // deleted again right here: where each is now
    readonly property var remaining: CutSaver.outputs.filter(file => !gone[file])
    property var written: []      // {start, end} of the clips just saved, for their pictures

    function look() { if (visible) CutSaver.lookAt(folder, parts.slice(0, files).map(p => p.name), type) }
    onFolderChanged: look()
    onFilesChanged: look()
    onTypingChanged: look()
    onTypeChanged: look()
    function folderOf(value) { return value === "" ? beside : value === "desktop" ? PlayerSettings.desktopFolder() : value }
    function shownPath(path) { return Qt.platform.os === "windows" ? path.replace(/\//g, "\\") : path }
    function start() {
        CutSaver.dismiss()
        look()
        if (!ready) return
        written = parts.map(p => ({start: p.start, end: p.end}))
        const ids = kept.map(t => t.id)
        cut.keep() // the names too
        gone = {}
        ui.saving = {path: ui.cutPath, duration: ui.duration, parts: written}
        CutSaver.save(ui.cutPath, parts, {folder: folder, tracks: ids, limit: limit * 1e6, upright: upright, join: join,
                                          mix: treated ? MixerController.mixOf(ids, levels(), cleaned(), limited) : ""})
    }
    // A deleted clip is not there any more: the next save makes it again, with other choices perhaps.
    function setSaved(file, saved) {
        const made = CutSaver.outputs.length === written.length ? [written[CutSaver.outputs.indexOf(file)]] : written // or all in one
        for (const part of cut.parts) if (made.some(p => p.start === part.start && p.end === part.end)) part.saved = saved
        cut.parts = cut.parts.slice()
        cut.keep()
    }
    function isClean(track) { const own = cut.cleaned[track.id]; return own === undefined ? track.clean : own }
    function setClean(id, value) { const all = Object.assign({}, cut.cleaned); all[id] = value; cut.cleaned = all }
    readonly property bool limited: cut.limited === undefined ? PlayerSettings.limitPeaks : cut.limited
    function cleaned() { return kept.filter(isClean).map(t => t.id) }
    function plainLevels() { const all = {}; for (const t of kept) all[t.id] = 1; return all }
    readonly property bool treated: goal !== "raw" && kept.length > 0
    function toggleTrack(id) { cut.trackOff = cut.trackOff.includes(id) ? cut.trackOff.filter(t => t !== id) : cut.trackOff.concat([id]) }
    // Here and not in their rows: what these do takes the rows away, and a row's own code ends with it.
    function chooseFolder(value) {
        choosing = false
        PlayerSettings.setCut("folder", value)
    }
    function watch(clip) {
        const window = cut.window
        cut.wasPaused = false
        CutSaver.dismiss()
        window.openPath(clip) // the cut screen closes with its recording
    }
    function pickFolder() {
        choosing = false
        cut.window.chooser().pickFolder(url => { PlayerSettings.setCut("folder", MediaFiles.localPath(url)); render.look() })
    }
    function closeTop() { // true: something here closed
        if (choosing) { choosing = false; return true }
        return false
    }
    onVisibleChanged: {
        choosing = again = false
        look()
    }
    Timer { running: render.visible && render.phase === "idle"; interval: 2000; repeat: true; onTriggered: render.look() } // a disk filled or unplugged meanwhile
    Connections {
        target: CutSaver
        function onStateChanged() {
            if (CutSaver.state !== "done") return
            for (const part of render.parts) part.saved = true
            render.cut.parts = render.cut.parts.slice()
            render.cut.savedAs = render.cut.ranges()
            render.cut.keep()
        }
    }

    Connections {
        target: ClipBin
        function onDeleted(path, id) {
            if (!CutSaver.outputs.includes(path)) return
            render.gone = Object.assign({}, render.gone, {[path]: id})
            render.setSaved(path, false)
        }
        function onRestored(path) {
            if (!render.gone[path]) return
            const rest = Object.assign({}, render.gone)
            delete rest[path]
            render.gone = rest
            render.setSaved(path, true)
        }
    }
    Shortcut { context: Qt.ApplicationShortcut; enabled: render.visible && render.phase === "idle"; sequence: "Ctrl+S"; onActivated: render.start() }
    Timer { id: keepNames; interval: 300; onTriggered: render.cut.keep() }
    Component.onDestruction: if (keepNames.running) cut.keep()

    Rectangle { // the cut screen behind it
        anchors.fill: parent
        color: Qt.alpha(render.glass.fill, 0.78)
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: render.choosing = false; onWheel: wheel => wheel.accepted = true }
    }

    component Dialog: Rectangle {
        anchors.centerIn: parent
        radius: Theme.tokens.radius.xl
        color: Qt.tint(render.glass.fill, Qt.alpha(render.glass.text, 0.05))
        border.width: 1
        border.color: render.glass.border
        clip: true
        MouseArea { anchors.fill: parent; onClicked: { render.choosing = false; render.forceActiveFocus() } }
    }
    component Heading: Label {
        color: render.glass.text
        textSize: Theme.tokens.type.label
        font.weight: Font.Bold
    }
    component Muted: Label { color: render.glass.textMuted; wrapMode: Text.WordWrap }
    component Warning: Label { color: render.glass.warning; wrapMode: Text.WordWrap; textSize: Theme.tokens.type.small; font.weight: Font.Medium }
    component Foot: Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 1
        height: 64
        color: render.glass.fill
        bottomLeftRadius: Theme.tokens.radius.xl - 1
        bottomRightRadius: Theme.tokens.radius.xl - 1
    }
    component Picture: Rectangle { // a moment of the recording
        property real at
        property int rank
        width: 104
        height: 58
        radius: 8
        color: "black"
        clip: true
        FilmStrip { visible: render.ui.hasVideo; anchors.fill: parent; frames: render.cut.film; from: parent.at; to: parent.at + 1; rank: parent.rank }
        Icon { visible: !render.ui.hasVideo; anchors.centerIn: parent; name: "graphic_eq"; size: 28; color: render.glass.textMuted }
    }

    // --- the settings
    Dialog {
        id: settings
        objectName: "cutSettings"
        visible: render.phase === "idle"
        width: Math.min(1040, render.width - 24)
        height: Math.min(render.height - 16, head.height + body.contentHeight + 24 + 64)

        Item {
            id: head
            width: parent.width
            height: 60
            Heading { x: 22; anchors.verticalCenter: parent.verticalCenter; text: render.strings.cut_render; textSize: Theme.tokens.type.heading }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                TextButton {
                    objectName: "cutDefaults"
                    visible: render.choice.join || render.choice.mixed || render.choice.limit > 0 || Object.keys(render.cut.levels).length > 0 || Object.keys(render.cut.cleaned).length > 0 || render.cut.limited !== undefined || render.choice.folder !== ""
                    style: "plain"
                    icon: "restart_alt"
                    text: render.strings.cut_defaults
                    onClicked: { for (const [name, value] of [["join", false], ["mixed", false], ["limit", 0], ["upright", false], ["folder", ""]]) PlayerSettings.setCut(name, value)
                                 render.cut.levels = {}; render.cut.cleaned = {}; render.cut.limited = undefined; render.cut.slice = 0.5 }
                }
            }
        }
        Flickable {
            id: body
            y: head.height
            width: parent.width
            height: parent.height - y - 64
            contentHeight: render.wide ? Math.max(nameColumn.height, choiceColumn.height) + 12 : nameColumn.height + 20 + choiceColumn.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            MouseArea { width: parent.width; height: Math.max(body.height, body.contentHeight); onClicked: { render.choosing = false; render.forceActiveFocus() } }

            Column {
                id: nameColumn
                x: 22
                y: render.wide ? 0 : choiceColumn.height + 20
                width: render.wide ? (settings.width - 72) * 0.46 : settings.width - 44
                spacing: 10
                ClipPreview { id: preview; objectName: "cutPreview"; render: render; width: parent.width; height: Math.round(Math.min(width * 9 / 16, render.height * (render.parts.length > 1 ? 0.33 : 0.42))) }
                Segmented {
                    objectName: "cutJoin"
                    visible: render.parts.length > 1
                    value: render.choice.join
                    options: [{value: false, label: render.strings.cut_apart.arg(render.parts.length)}, {value: true, label: render.strings.cut_together}]
                    onChosen: value => PlayerSettings.setCut("join", value)
                }
                Heading { text: render.files > 1 ? render.strings.cut_names : render.strings.cut_name }
                Row {
                    visible: render.some
                    spacing: 6
                    Muted {
                        objectName: "cutLeftOut"
                        width: Math.min(implicitWidth, nameColumn.width - againButton.width - 6)
                        anchors.verticalCenter: parent.verticalCenter
                        text: (render.again ? render.strings.cut_with_saved : render.strings.cut_left_out).arg(render.cut.parts.length - render.fresh.length)
                    }
                    TextButton {
                        id: againButton
                        objectName: "cutAgain"
                        implicitHeight: 28
                        padding: 9
                        fontSize: Theme.tokens.type.small
                        text: render.again ? render.strings.cut_leave_out : render.strings.cut_include
                        onClicked: render.again = !render.again
                    }
                }
                Repeater {
                    model: render.parts.length
                    Row {
                        id: clip
                        required property int index
                        readonly property var part: render.parts[index] || {start: 0, end: 0, name: ""}
                        readonly property bool named: index < render.files
                        readonly property string problem: render.problems[index] || ""
                        readonly property string given: render.typing >= 0 && render.disk.names[index] === part.name ? render.disk.given[index] : ""
                        width: nameColumn.width
                        spacing: 12
                        Picture {
                            at: clip.part.start
                            rank: 2 + clip.index
                            visible: render.parts.length > 1 // alone it is the picture above
                            border.width: preview.index === clip.index ? 2 : 0
                            border.color: Theme.accent
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: preview.choose(clip.index) }
                        }
                        Column {
                            width: parent.width - (render.parts.length > 1 ? 116 : 0)
                            spacing: 3
                            Rectangle {
                                visible: clip.named
                                width: parent.width
                                height: 34
                                radius: 9
                                color: render.glass.controlSubtle
                                border.width: nameInput.activeFocus ? 2 : 1
                                border.color: clip.problem ? render.glass.warning : nameInput.activeFocus ? Theme.accent : render.glass.border
                                Icon { x: 9; anchors.verticalCenter: parent.verticalCenter; name: "edit"; size: 17; color: render.glass.textMuted }
                                TextInput {
                                    id: nameInput
                                    objectName: "cutName-" + clip.index
                                    x: 33
                                    width: parent.width - x - suffix.width - 16
                                    height: parent.height
                                    verticalAlignment: TextInput.AlignVCenter
                                    clip: true
                                    color: render.glass.text
                                    selectionColor: Theme.accent
                                    selectedTextColor: Theme.onAccent
                                    selectByMouse: true
                                    activeFocusOnTab: true
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Math.round(Theme.tokens.type.body * TextSize.scale)
                                    font.weight: Font.DemiBold
                                    Accessible.role: Accessible.EditableText
                                    Accessible.name: render.strings.cut_name
                                    text: clip.part.name
                                    onTextEdited: {
                                        render.parts[clip.index].name = text // not a new array: this field would lose the cursor
                                        ++render.typing
                                        keepNames.restart()
                                    }
                                    onActiveFocusChanged: { if (activeFocus) { render.choosing = false; selectAll() } else render.cut.keep() }
                                    Keys.onReturnPressed: render.forceActiveFocus()
                                    Keys.onEnterPressed: render.forceActiveFocus()
                                }
                                Muted { id: suffix; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: render.type }
                            }
                            Heading { visible: !clip.named; text: render.strings.cut_nth.arg(clip.index + 1) }
                            Muted {
                                width: parent.width
                                text: Format.exact(clip.part.start, render.strings) + " – " + Format.exact(clip.part.end, render.strings) + ", " + Format.length(clip.part.end - clip.part.start, render.strings)
                                textSize: Theme.tokens.type.small
                                font.features: {"tnum": 1}
                            }
                            Warning {
                                objectName: "cutNameNote-" + clip.index
                                visible: text !== ""
                                width: parent.width
                                text: {
                                    if (!clip.named || render.typing < 0) return "" // typing: the name changes in place
                                    if (clip.problem === "empty") return render.strings.cut_name_empty
                                    if (clip.problem === "long") return render.strings.cut_name_long
                                    if (clip.problem) return render.strings.cut_name_signs.arg("\\ / : * ? \" < > |")
                                    return clip.given !== "" && clip.given !== clip.part.name.trim() ? render.strings.cut_name_taken.arg(clip.given) : ""
                                }
                            }
                        }
                    }
                }
                Item { width: 1; height: 6 }
                Column {
                    width: parent.width
                    spacing: 7
                    Heading { text: render.strings.cut_where }
                    Rectangle {
                        id: folderBox
                        width: parent.width
                        height: 48
                        radius: 11
                        color: render.glass.control
                        Icon { x: 13; anchors.verticalCenter: parent.verticalCenter; name: "folder"; filled: true; size: 21; color: render.glass.text }
                        Label {
                            objectName: "cutFolder"
                            x: 44
                            width: parent.width - x - changeFolder.width - 16
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideMiddle
                            text: render.shownPath(render.folder)
                            color: render.glass.text
                        }
                        TextButton {
                            id: changeFolder
                            objectName: "cutChange"
                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            text: render.strings.cut_change
                            onClicked: { render.forceActiveFocus(); render.choosing = !render.choosing }
                        }
                    }
                    Muted { visible: (render.limit === 0 || render.join) && !CutSaver.exactStart(render.ui.cutPath); width: parent.width; text: render.strings.cut_early; textSize: Theme.tokens.type.small }
                }
            }
            Column {
                id: choiceColumn
                x: render.wide ? nameColumn.x + nameColumn.width + 28 : 22
                width: render.wide ? settings.width - x - 22 : settings.width - 44
                spacing: 16

                Column {
                    width: parent.width
                    spacing: 8
                    GoalCard {
                        objectName: "cutGoalRaw"
                        width: parent.width
                        main: true
                        icon: "video_file"
                        title: render.strings.goal_raw
                        note: render.tracks.length > 1 ? render.strings.goal_raw_note : render.strings.goal_raw_note_one
                        chosen: render.goal === "raw"
                        onClicked: render.choose("raw")
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        GoalCard {
                            id: soundGoal
                            objectName: "cutGoalSound"
                            visible: render.tracks.length > 0
                            width: shareGoal.visible ? (parent.width - 8) / 2 : parent.width
                            height: Math.max(implicitHeight, shareGoal.implicitHeight)
                            icon: "tune"
                            title: render.strings.goal_sound
                            note: render.tracks.length > 1 ? render.strings.goal_sound_note : render.strings.goal_sound_note_one
                            chosen: render.goal === "sound"
                            onClicked: render.choose("sound")
                        }
                        GoalCard {
                            id: shareGoal
                            objectName: "cutGoalShare"
                            visible: CutSaver.canShrink && render.ui.hasVideo
                            width: soundGoal.visible ? (parent.width - 8) / 2 : parent.width
                            height: Math.max(implicitHeight, soundGoal.implicitHeight)
                            icon: "upload_file"
                            title: render.strings.goal_share
                            note: render.strings.goal_share_note
                            chosen: render.goal === "share"
                            onClicked: render.choose("share")
                        }
                    }
                    Column {
                        visible: render.goal === "share"
                        width: parent.width
                        topPadding: 4
                        spacing: 7
                        Heading { text: render.strings.cut_size }
                        Segmented {
                            objectName: "cutLimit"
                            value: render.choice.limit
                            options: [10, 20, 50, 100].map(mb => ({value: mb, label: mb + " MB"}))
                            onChosen: value => PlayerSettings.setCut("limit", value)
                        }
                        Warning { objectName: "cutTooLong"; visible: render.tooLong; width: parent.width; text: render.strings.cut_too_long.arg(render.limit).arg(Format.length(CutSaver.longest(render.limit * 1e6), render.strings)) }
                        Heading { visible: preview.wide; topPadding: 6; text: render.strings.cut_shape }
                        Segmented {
                            objectName: "cutShape"
                            visible: preview.wide
                            value: render.choice.upright
                            options: [{value: false, label: render.strings.cut_shape_same}, {value: true, label: render.strings.cut_shape_upright + " (9:16)"}]
                            onChosen: value => PlayerSettings.setCut("upright", value)
                        }
                        Muted { visible: render.upright >= 0; width: parent.width; textSize: Theme.tokens.type.small; text: render.strings.cut_shape_note }
                    }
                }

                Column {
                    width: parent.width
                    spacing: 7
                    Item {
                        width: parent.width
                        height: 22
                        Heading {
                            id: soundHeading
                            anchors.verticalCenter: parent.verticalCenter
                            text: render.tracks.length === 0 ? render.strings.cut_sounds : render.tracks.length === 1 ? render.strings.cut_sound_one : render.strings.cut_sound_which
                        }
                        Muted {
                            visible: render.tracks.length > 1
                            x: soundHeading.width + 12
                            anchors.verticalCenter: parent.verticalCenter
                            wrapMode: Text.NoWrap
                            width: Math.min(implicitWidth, parent.width - x - allNone.width - 8)
                            text: render.strings.n_of_m.arg(render.kept.length).arg(render.tracks.length)
                        }
                        Row {
                            id: allNone
                            visible: render.tracks.length > 2
                            width: visible ? implicitWidth : 0
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            TextButton { objectName: "cutAllTracks"; implicitHeight: 26; padding: 9; fontSize: Theme.tokens.type.small; text: render.strings.cut_all; onClicked: render.cut.trackOff = [] }
                            TextButton { objectName: "cutNoTracks"; implicitHeight: 26; padding: 9; fontSize: Theme.tokens.type.small; text: render.strings.cut_none; onClicked: render.cut.trackOff = render.tracks.map(t => t.id) }
                        }
                    }
                    Muted { visible: render.tracks.length === 0; width: parent.width; text: render.strings.cut_sound_empty }
                    Repeater {
                        model: render.tracks.length
                        Item {
                            id: track
                            required property int index
                            readonly property var info: render.tracks[index] || {id: 0, name: "", gain: 1}
                            readonly property bool on: !render.cut.trackOff.includes(info.id)
                            readonly property bool silent: SilenceCheck.silent.includes(info.id)
                            objectName: "cutTrack-" + index
                            width: parent.width
                            height: 44
                            activeFocusOnTab: true
                            Accessible.role: Accessible.CheckBox
                            Accessible.name: trackName.text
                            Accessible.checked: on
                            Keys.onReturnPressed: render.toggleTrack(info.id)
                            Rectangle {
                                id: trackBox
                                width: level.visible ? parent.width * 0.32 : parent.width
                                height: 38
                                anchors.verticalCenter: parent.verticalCenter
                                radius: 10
                                color: Qt.alpha(render.glass.text, trackMouse.containsMouse ? 0.16 : track.on ? 0.10 : 0.05)
                                CheckMark { x: 10; anchors.verticalCenter: parent.verticalCenter; on: track.on }
                                Label {
                                    id: trackName
                                    x: 40
                                    width: parent.width - x - (silentNote.visible ? silentNote.width + 18 : 10)
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Format.trackName(track.info, render.strings)
                                    color: track.on ? render.glass.text : render.glass.textMuted
                                    font.weight: Font.DemiBold
                                }
                                Muted { id: silentNote; visible: track.silent && !level.visible; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: render.strings.cut_silent; textSize: Theme.tokens.type.small }
                                FocusRing { target: track; targetRadius: 10 }
                                MouseArea { id: trackMouse; anchors.fill: parent; hoverEnabled: true; onClicked: render.toggleTrack(track.info.id) }
                            }
                            Item { // how loud it is in the clip; the player's own mixer stays as it is
                                id: level
                                objectName: "cutLevel-" + track.index
                                visible: render.treated && track.on
                                anchors.left: trackBox.right
                                anchors.leftMargin: 12
                                anchors.right: parent.right
                                height: parent.height
                                TrackSlider {
                                    objectName: "cutLevelSlider"
                                    anchors.left: parent.left
                                    anchors.right: levelValue.left
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    from: 0
                                    to: Math.max(2, track.info.gain)
                                    value: render.level(track.info)
                                    stepSize: 0.01
                                    mark: 1
                                    name: trackName.text
                                    onMoved: value => render.setLevel(track.info.id, Math.abs(value - 1) < 0.04 ? 1 : value)
                                }
                                Label {
                                    id: levelValue
                                    objectName: "cutLevelValue"
                                    anchors.right: levelClean.left
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 46 * TextSize.scale
                                    horizontalAlignment: Text.AlignRight
                                    text: Math.round(render.level(track.info) * 100) + "%"
                                    color: render.glass.text
                                    font.weight: Font.Bold
                                    font.features: {"tnum": 1}
                                }
                                CleanChip {
                                    id: levelClean
                                    objectName: "cutLevelClean"
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    on: render.isClean(track.info)
                                    name: trackName.text
                                    onClicked: render.setClean(track.info.id, !on)
                                }
                            }
                        }
                    }
                    Warning { visible: render.tracks.length > 0 && render.kept.length === 0; width: parent.width; text: render.nothing ? render.strings.cut_sound_needed : render.strings.cut_sound_none }
                    Item {
                        visible: render.treated
                        width: parent.width
                        height: Math.max(44, limitWords.height)
                        Column {
                            id: limitWords
                            width: parent.width - limitSwitch.width - 16
                            anchors.verticalCenter: parent.verticalCenter
                            Label { width: parent.width; text: render.strings.limit_title; color: render.glass.text; font.weight: Font.DemiBold }
                            Muted { width: parent.width; textSize: Theme.tokens.type.small; text: render.strings.limit_desc }
                        }
                        ToggleSwitch {
                            id: limitSwitch
                            objectName: "cutLimited"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            checked: render.limited
                            name: render.strings.limit_title
                            onToggled: render.cut.limited = !checked
                        }
                    }
                }
            }
        }
        Foot {
            TextButton {
                id: backButton
                objectName: "cutSettingsBack"
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                style: "plain"
                icon: "arrow_back"
                iconSize: 20
                text: settings.width < 700 ? "" : render.strings.cut_without
                Accessible.name: render.strings.cut_without
                onClicked: render.cut.back()
            }
            Label {
                objectName: "cutRoom"
                readonly property bool bad: !render.disk.unknown && (!render.disk.ok || render.disk.free <= render.room)
                anchors.right: goButton.left
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, goButton.x - backButton.x - backButton.width - 22)
                height: parent.height
                verticalAlignment: Text.AlignVCenter
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                textSize: Theme.tokens.type.small
                color: bad ? render.glass.warning : render.glass.textMuted
                text: render.disk.unknown ? "" : !render.disk.ok ? render.strings.cut_no_folder
                      : bad ? render.strings.cut_no_room.arg(Format.bytes(render.room)).arg(Format.bytes(render.disk.free))
                      : render.limit > 0 ? "" : render.strings.cut_about.arg(Format.bytes(render.size))
            }
            TextButton {
                id: goButton
                objectName: "cutGo"
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 40
                style: "primary"
                opacity: render.ready ? 1 : 0.4
                text: render.strings.cut_go.arg(render.files)
                onClicked: { render.forceActiveFocus(); render.start() }
            }
        }
        Rectangle { // where to: over everything, or the body would cut it off
            objectName: "cutFolderMenu"
            visible: render.choosing
            readonly property point at: visible && body.contentY + settings.height + nameColumn.height + body.width >= 0 ? folderBox.mapToItem(settings, 0, 0) : Qt.point(0, 0)
            x: at.x + folderBox.width - width
            y: Math.max(8, at.y - height - 6)
            width: Math.min(380, folderBox.width)
            height: folderRows.height + 12
            radius: 14
            color: render.cut.raised
            border.width: 1
            border.color: render.glass.border
            MouseArea { anchors.fill: parent }
            Column {
                id: folderRows
                x: 6
                y: 6
                width: parent.width - 12
                Repeater {
                    model: {
                        const list = [{value: "", icon: "video_file", text: render.strings.cut_beside}, {value: "desktop", icon: "desktop_windows", text: render.strings.cut_desktop}]
                        if (render.choice.folder !== "" && render.choice.folder !== "desktop") list.push({value: render.choice.folder, icon: "folder", text: render.shownPath(render.choice.folder)})
                        return list.concat([{value: null, icon: "folder_open", text: render.strings.cut_other}])
                    }
                    Item {
                        id: folderRow
                        required property var modelData
                        required property int index
                        readonly property string place: modelData.value === null ? "" : render.folderOf(modelData.value)
                        readonly property var state_: place !== "" ? CutSaver.folders[place] : null
                        readonly property bool asked: render.choosing
                        onAskedChanged: if (asked && place !== "" && place !== render.folder) CutSaver.lookAt(place)
                        Component.onCompleted: if (asked && place !== "" && place !== render.folder) CutSaver.lookAt(place)
                        objectName: "cutFolderRow-" + index
                        width: folderRows.width
                        height: 42
                        activeFocusOnTab: true
                        Accessible.role: Accessible.MenuItem
                        Accessible.name: modelData.text
                        Keys.onReturnPressed: choose()
                        function choose() {
                            if (modelData.value === null) { render.pickFolder(); return }
                            render.chooseFolder(modelData.value)
                        }
                        Rectangle { anchors.fill: parent; radius: 10; color: render.glass.control; opacity: folderMouse.containsMouse ? 1 : 0 }
                        FocusRing { target: folderRow; targetRadius: 10 }
                        Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: folderRow.modelData.value === render.choice.folder ? "check" : folderRow.modelData.icon; size: 21; color: render.glass.textMuted }
                        Label { x: 42; width: parent.width - x - freeText.width - 20; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle; text: folderRow.modelData.text; color: render.glass.text; font.weight: Font.DemiBold }
                        Muted { id: freeText; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; textSize: Theme.tokens.type.small; text: !folderRow.state_ ? "" : folderRow.state_.ok ? render.strings.cut_free.arg(Format.bytes(folderRow.state_.free)) : render.strings.cut_unreachable }
                        MouseArea { id: folderMouse; anchors.fill: parent; hoverEnabled: true; onClicked: folderRow.choose() }
                    }
                }
            }
        }
    }

    // --- writing
    Dialog {
        objectName: "cutSaving"
        visible: render.phase === "saving"
        width: Math.min(560, render.width - 24)
        height: savingColumn.height + 40 + 64
        Column {
            id: savingColumn
            x: 22
            y: 20
            width: parent.width - 44
            spacing: 16
            Heading { width: parent.width; text: render.strings.cut_saving; textSize: Theme.tokens.type.heading }
            Rectangle {
                width: parent.width
                height: 6
                radius: 3
                color: render.glass.track
                Rectangle {
                    width: parent.width * CutSaver.progress
                    height: parent.height
                    radius: 3
                    color: Theme.accent
                    Behavior on width { NumberAnimation { duration: 150 } }
                }
            }
            Muted { width: parent.width; text: render.strings.cut_only_read }
        }
        Foot {
            TextButton {
                objectName: "cutStop"
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: render.strings.cut_stop
                onClicked: { CutSaver.cancel(); render.cut.window.showToast(render.strings.cut_stopped, 4000) }
            }
        }
    }

    // --- it failed
    Dialog {
        objectName: "cutFailed"
        visible: render.phase === "failed"
        width: Math.min(660, render.width - 24)
        height: failedColumn.height + 40 + failedFoot.height
        Column {
            id: failedColumn
            x: 22
            y: 20
            width: parent.width - 44
            spacing: 12
            Row {
                spacing: 10
                Icon { name: "warning"; filled: true; size: 28; color: render.glass.warning }
                Heading { anchors.verticalCenter: parent.verticalCenter; text: render.strings.cut_failed; textSize: Theme.tokens.type.heading }
            }
            Label {
                objectName: "cutWhy"
                width: parent.width
                wrapMode: Text.WordWrap
                color: render.glass.text
                text: CutSaver.problem === "folder" ? render.strings.cut_why_folder.arg(render.shownPath(render.folder))
                      : CutSaver.problem === "full" ? render.strings.cut_why_full.arg(render.shownPath(render.folder))
                      : CutSaver.problem === "source" ? render.strings.cut_why_source : render.strings.cut_why_other.arg(CutSaver.error)
            }
            Muted { width: parent.width; text: render.strings.cut_safe }
        }
        Foot {
            id: failedFoot
            height: failedButtons.height + 28
            Flow {
                id: failedButtons
                x: 14
                y: 14
                width: parent.width - 28
                spacing: 8
                layoutDirection: Qt.RightToLeft
                TextButton { objectName: "cutOtherFolder"; implicitHeight: 40; style: CutSaver.problem === "source" || CutSaver.problem === "other" ? "control" : "primary"; text: render.strings.cut_other; onClicked: { CutSaver.dismiss(); render.pickFolder() } }
                TextButton { objectName: "cutRetry"; implicitHeight: 40; style: CutSaver.problem === "source" || CutSaver.problem === "other" ? "primary" : "control"; icon: "refresh"; text: render.strings.cut_retry; onClicked: render.start() }
                TextButton { objectName: "cutFailedBack"; implicitHeight: 40; style: "plain"; icon: "arrow_back"; text: render.strings.cut_edit; onClicked: render.cut.back() }
            }
        }
    }

    // --- done
    Dialog {
        objectName: "cutDone"
        visible: render.phase === "done"
        width: Math.min(760, render.width - 24)
        height: Math.min(render.height - 16, 64 + doneList.contentHeight + doneNote.height + 24 + 64)
        Row {
            x: 22
            y: 18
            spacing: 10
            Icon { name: "check_circle"; filled: true; size: 28; color: render.glass.success }
            Heading { anchors.verticalCenter: parent.verticalCenter; text: render.strings.cut_saved.arg(CutSaver.outputs.length); textSize: Theme.tokens.type.heading }
        }
        ListView {
            id: doneList
            x: 22
            y: 60
            width: parent.width - 44
            height: parent.height - y - doneNote.height - 20 - 64
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            model: render.phase === "done" ? CutSaver.outputs : []
            delegate: Item {
                id: made
                required property string modelData
                required property int index
                readonly property var range: render.written[index] || {start: 0, end: 0}
                readonly property real buttons: watch.width + copy.width + bin.width + 20
                readonly property real length: CutSaver.outputs.length === 1 ? render.written.reduce((sum, p) => sum + p.end - p.start, 0) : range.end - range.start
                objectName: "cutMade-" + index
                width: doneList.width
                readonly property real missing: CutSaver.missing[index] || 0 // s the recording did not give
                readonly property string now: render.gone[modelData] || "" // deleted: here
                height: 68
                // The row itself is the file: held and pulled, it goes into a chat or a folder. A copy: the clip stays where it is.
                Row {
                    visible: made.now !== ""
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "folder"; size: 22; color: render.glass.textMuted }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: made.width - 60 - undoDelete.width
                        Label { width: parent.width; elide: Text.ElideMiddle; text: made.modelData.split(/[\\/]/).pop(); color: render.glass.textMuted; font.weight: Font.DemiBold }
                        Muted { objectName: "cutMovedTo-" + made.index; width: parent.width; wrapMode: Text.NoWrap; elide: Text.ElideMiddle; textSize: Theme.tokens.type.small; text: render.strings.clip_moved.arg(render.shownPath(made.now.replace(/\/[^\/]*$/, ""))) }
                    }
                }
                TextButton { id: undoDelete; objectName: "cutUndelete-" + made.index; visible: made.now !== ""; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; icon: "undo"; text: render.strings.cut_undo; onClicked: ClipBin.restore(made.now) }
                Rectangle { visible: made.now === ""; anchors.fill: parent; anchors.margins: 1; radius: 12; color: render.glass.control; opacity: grab.containsMouse || grab.pressed ? 0.6 : 0 }
                Item {
                    id: carried
                    Drag.dragType: Drag.Automatic
                    Drag.supportedActions: Qt.CopyAction
                    Drag.proposedAction: Qt.CopyAction
                    Drag.mimeData: ({"text/uri-list": MediaFiles.uriList(made.modelData)})
                    Drag.hotSpot: Qt.point(12, 12)
                    Drag.active: grab.drag.active
                    Drag.onDragFinished: render.cut.window.draggingOut = false
                }
                MouseArea {
                    id: grab
                    visible: made.now === ""
                    objectName: "cutGrab-" + made.index
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    drag.target: carried
                    onPressed: {
                        render.cut.window.draggingOut = true
                        still.grabToImage(image => carried.Drag.imageSource = image.url)
                    }
                    onReleased: render.cut.window.draggingOut = false
                    onCanceled: if (!drag.active) render.cut.window.draggingOut = false
                }
                Picture { id: still; visible: made.now === ""; x: 5; anchors.verticalCenter: parent.verticalCenter; at: made.range.start; rank: 2 + made.index }
                Column {
                    visible: made.now === ""
                    x: 121
                    width: parent.width - x - made.buttons - 12
                    anchors.verticalCenter: parent.verticalCenter
                    Label { width: parent.width; elide: Text.ElideMiddle; text: made.modelData.split(/[\\/]/).pop(); color: render.glass.text; font.weight: Font.DemiBold }
                    Muted { width: parent.width; textSize: Theme.tokens.type.small; objectName: "cutMadeWords-" + made.index; color: made.missing > 0 ? render.glass.warning : render.glass.textMuted
                            text: Format.length(made.length - made.missing, render.strings) + ", " + Format.bytes(CutSaver.fileSize(made.modelData)) + ", "
                                  + (made.missing > 0 ? render.strings.cut_missing.arg(Format.length(made.missing, render.strings)) : render.strings.cut_checked) }
                }
                TextButton { // into ClipBin: it can be taken back
                    id: bin
                    objectName: "cutDelete-" + made.index
                    visible: made.now === ""
                    anchors.right: copy.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    style: "plain"
                    icon: "delete"
                    text: doneList.width < 560 ? "" : render.strings.clip_delete
                    Accessible.name: render.strings.clip_delete
                    onClicked: ClipBin.put(made.modelData, render.strings.bin_title)
                }
                TextButton {
                    id: copy
                    objectName: "cutCopy-" + made.index
                    visible: made.now === ""
                    anchors.right: watch.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    icon: "content_copy"
                    text: doneList.width < 560 ? "" : render.strings.copy
                    Accessible.name: render.strings.copy
                    onClicked: render.cut.window.copyFiles([made.modelData])
                }
                TextButton {
                    id: watch
                    objectName: "cutWatch-" + made.index
                    visible: made.now === ""
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    icon: "play_arrow"
                    iconFilled: true
                    text: render.strings.cut_watch
                    onClicked: render.watch(made.modelData)
                }
            }
        }
        Column {
            id: doneNote
            x: 22
            anchors.bottom: doneFoot.top
            anchors.bottomMargin: 12
            width: parent.width - 44
            spacing: 6
            Label { objectName: "cutShareHint"; width: parent.width; wrapMode: Text.WordWrap; text: render.strings.cut_share_hint; color: render.glass.text }
            Muted { width: parent.width; text: render.strings.cut_untouched; textSize: Theme.tokens.type.small }
        }
        Foot {
            id: doneFoot
            TextButton {
                objectName: "cutDoneBack"
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                style: "plain"
                icon: "arrow_back"
                iconSize: 20
                text: render.strings.cut_back
                onClicked: { CutSaver.dismiss(); render.cut.leave() }
            }
            TextButton {
                objectName: "cutCopyAll"
                visible: render.remaining.length > 1
                anchors.right: showInFolder.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 40
                icon: "content_copy"
                text: render.strings.copy_all
                onClicked: render.cut.window.copyFiles(render.remaining)
            }
            TextButton {
                id: showInFolder
                objectName: "cutShowInFolder"
                visible: render.remaining.length > 0
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 40
                style: "primary"
                icon: "folder_open"
                text: render.strings.show_in_folder
                onClicked: MediaFiles.showInFolder(render.remaining[0])
            }
        }
    }
}
