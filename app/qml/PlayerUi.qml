import QtQuick
import EchoPlay
import "Format.js" as Format

// Everything over the video. Main.qml keeps the startup sequence and mpv's setup; this reads mpv only through
// observed values (a synchronous get can stall the render loop) and polls the position on a timer, never per frame.
Item {
    id: ui

    required property MpvItem mpv
    required property var window
    required property WindowChrome chrome
    required property string mediaTitle
    property bool forceChrome: false // bench: a bar and a popover stay open, the worst case for the video

    anchors.fill: parent

    readonly property var player: ui // for loaded parts: inside them, "ui" is their own property
    readonly property alias backdrop: glassBackdrop
    readonly property alias bar: controlBar
    readonly property alias resumeCard: resumeLoader.item

    // mpv's state, as observed.
    property bool paused: false
    property bool eofReached: false
    readonly property bool ended: eofReached && paused // "Stop" at the end: mpv holds the last frame, paused
    property bool muted: false
    property real volume: 100
    property real speed: 1
    property real duration: 0
    property real position: 0
    property var trackList: []
    property var subtitleTrack: false
    property real loopA: -1 // the A-B loop's ends in seconds, -1 while not set
    property real loopB: -1
    property var chapterList: [] // mpv's chapter-list: {title, time}
    property real chapterStepAt: 0 // when a chapter key was pressed: the chapter it lands on gets a toast
    property real videoZoom: 0 // mpv's video-zoom: log2, 0 = 100%
    property int videoRotate: 0
    property real videoAspect: -1 // -1: the clip's own
    property real subDelay: 0 // seconds
    property real audioDelay: 0
    readonly property bool pictureChanged: ["brightness", "contrast", "saturation", "gamma"].some(name => PlayerSettings.picture[name] !== 0)
                                           || videoZoom !== 0 || videoRotate !== 0 || videoAspect !== -1

    readonly property var tracks: MixerController.tracks
    readonly property bool hasVideo: trackList.some(t => t.type === "video")
    readonly property var subtitleTracks: trackList.filter(t => t.type === "sub")
    readonly property bool fullScreen: window.visibility === Window.FullScreen

    // "" or the open popover: "mixer", "quick", "subtitles", "picture", "info" (clip info), "menu" (the right-click
    // menu).
    property string popover: forceChrome ? "mixer" : ""
    property point menuAt // where the right-click was, in this item
    property string menuPath // the clip it is about
    property bool menuForRow: false // a playlist row's
    property bool playlistOpen: false
    property bool settingsOpen: false
    // Opening anything, by mouse or by key, is doing something else: the resume question is over.
    onPopoverChanged: if (popover !== "") window.resumeOffer = null
    onPlaylistOpenChanged: if (playlistOpen) window.resumeOffer = null
    onSettingsOpenChanged: if (settingsOpen) window.resumeOffer = null
    // Once ever, and never in a bench run. Opening the mixer counts as seeing it.
    readonly property bool hintShown: !forceChrome && !PlayerSettings.firstRunHintDone && tracks.length >= 2
    readonly property bool noSound: tracks.length > 0 && !tracks.some(t => t.enabled)
    // Sounds are on, but mpv has no device for them: unplugged, or taken by another program. For a moment that is so after every
    // new start, too.
    property string output: ""
    readonly property bool silent: tracks.some(t => t.enabled) && output === "" && !ended
    property bool noDevice: false
    onSilentChanged: silent ? noDeviceSoon.restart() : (noDeviceSoon.stop(), noDevice = false)
    Timer { id: noDeviceSoon; interval: 1500; onTriggered: ui.noDevice = true }
    readonly property string subtitleName: {
        const selected = subtitleTracks.find(t => t.id === subtitleTrack)
        return selected ? trackLabel(selected) : I18n.strings.off
    }

    function togglePopover(name) {
        popover = popover === name ? "" : name
        if (popover !== "") playlistOpen = false // both live at the bar's right end
        if (name === "mixer") PlayerSettings.firstRunHintDone = true
    }
    function toggleFullScreen() { chrome.toggleFullScreen() }
    function openMenu(x, y, path, forRow) {
        menuAt = Qt.point(x, y)
        menuPath = path
        menuForRow = forRow
        popover = ""
        popover = "menu" // a second right-click opens it anew, at the new place
    }
    // A subtitle track: its title and language ("Signs · English"), either one, else "Track N".
    function trackLabel(track) {
        const lang = I18n.trackLanguage(track.lang || "")
        if (track.title && lang && track.title !== lang) return track.title + " · " + lang
        return track.title || lang || I18n.strings.track_n.arg(track.id)
    }
    function openSettings() {
        popover = ""
        settingsOpen = true
    }
    function installUpdate() {
        if (UpdateCheck.setupUrl) Updater.install(UpdateCheck.setupUrl, UpdateCheck.setupSha256, UpdateCheck.latestVersion)
        else Qt.openUrlExternally(UpdateCheck.releasesUrl) // the release has no setup EchoPlay can use
    }
    function downloadText() {
        if (Updater.state === "installing") return I18n.strings.update_restart
        const mb = bytes => Math.round(bytes / 1048576)
        const progress = Updater.onClose ? I18n.strings.download_progress_close : I18n.strings.download_progress
        return progress.arg(mb(Updater.received)).arg(mb(Updater.total))
    }
    // Dragged, the bar asks for far more pictures than mpv can show, and each new jump cut the last one short: none came until
    // the hand rested. So one at a time, then the newest. An exact one is where the hand let go: at once.
    property real nextSeek: -1
    Timer { id: seekRuns; interval: 500; onTriggered: ui.seekOn() } // no answer (the end of the file)
    function seekTo(seconds, exact) {
        position = seconds
        if (exact) { nextSeek = -1; seekRuns.stop(); window.dropSeekBar(seconds); return }
        nextSeek = seconds
        if (!seekRuns.running) seekOn()
    }
    function seekOn() {
        if (nextSeek < 0) return
        mpv.command(["seek", nextSeek, "absolute+keyframes"])
        nextSeek = -1
        seekRuns.restart()
    }
    // The top thing closes first. False: nothing was open.
    function closeTop() {
        if (cutLoader.item) { cutLoader.item.closeTop(); return true }
        if (settings.item) return settings.item.closeTop()
        if (settingsOpen) { settingsOpen = false; return true } // still being built (asynchronous): Esc closes it all the same
        if (popover !== "") { popover = ""; return true }
        if (playlistOpen) { playlistOpen = false; return true }
        return false
    }
    function flashVolume() { flash.request() }
    function sweepArrows(forward) { sweep.play(forward) }
    // mpv's three steps: its start here, its end here, off. The bar comes up to show them on the seek bar.
    function cycleLoop() {
        const now = mpv.observed("time-pos") || 0
        window.showToast(loopA < 0 ? I18n.strings.loop_start.arg(Format.time(now))
                         : loopB < 0 ? I18n.strings.loop_on.arg(Format.time(Math.min(loopA, now))).arg(Format.time(Math.max(loopA, now)))
                         : I18n.strings.loop_off, 2500)
        wake()
        mpv.command(["ab-loop"])
    }
    // Clips taken out of this recording: CutScreen, over everything. Their marks stay with the recording (CutMarks).
    property bool cutOpen: false
    readonly property var cutScreen: cutLoader.item
    property string cutPath: "" // the recording it is about
    property var cutMarks: ({}) // this recording's, for the bar's button
    property real framesPerSecond: 0
    readonly property bool canCut: duration > 0.4 && cutPath !== "" && !/^[a-z][a-z0-9+.-]+:\/\//i.test(cutPath) // a link has no file to cut
    readonly property real cutTop: cutLoader.item ? cutLoader.item.videoTop : 0 // what it covers of the picture's place
    readonly property real cutBottom: cutLoader.item ? cutLoader.item.videoBottom : 0
    function readCutMarks() { cutMarks = duration > 0 ? CutMarks.marks(cutPath, duration) : {} }
    function openCut() {
        if (!canCut) return
        // Another recording's clips are being written: one at a time, or it would be unclear whose were saved.
        if (CutSaver.state === "saving") { window.showToast(I18n.strings.cut_saving, 3000); return }
        CutSaver.dismiss()
        popover = ""
        playlistOpen = settingsOpen = false
        window.resumeOffer = null
        window.hideToast() // an "Undo" there would change the marks behind the open screen's back
        cutOpen = true
    }
    // "That was good": a clip as long as the user's own length, most of it before now, since one presses after it happened.
    // The video plays on. The bar comes up to show the clip on the seek bar.
    function markMoment() {
        if (!canCut) return
        const path = cutPath, length = duration, before = cutMarks, seconds = PlayerSettings.cut.seconds
        const made = CutMarks.mark(path, length, mpv.observed("time-pos") || 0, seconds * 0.75, seconds * 0.25)
        if (!made.change) return
        readCutMarks()
        wake()
        const text = I18n.strings["mark_" + made.change].arg(made.number)
        if (made.change === "none") { window.showToast(text, 2500); return }
        window.showToast(text + "  " + Format.time(made.start) + " – " + Format.time(made.end), 5000, I18n.strings.cut_undo, () => {
            CutMarks.keep(path, length, before.parts || [], !!before.saved)
            readCutMarks()
        })
    }
    onCutOpenChanged: if (!cutOpen) readCutMarks()
    property var saving: null // {path, duration, parts: [{start, end}]}: what CutSaver is writing
    Connections {
        target: CutSaver
        function onStateChanged() { // the recording was changed for another one while the clips were written
            if (ui.cutOpen || (CutSaver.state !== "done" && CutSaver.state !== "failed")) return
            if (CutSaver.state === "done" && ui.saving) { // the clip screen is gone and cannot say so in its marks
                const marks = JSON.parse(JSON.stringify(CutMarks.marks(ui.saving.path, ui.saving.duration).parts || [])) // our own objects: C++'s are copied on every read
                for (const mark of marks) if (ui.saving.parts.some(p => p.start === mark.start && p.end === mark.end)) mark.saved = true
                CutMarks.keep(ui.saving.path, ui.saving.duration, marks, marks.every(mark => mark.saved))
                ui.readCutMarks()
            }
            ui.window.showToast(CutSaver.state === "done" ? I18n.strings.cut_saved.arg(CutSaver.outputs.length) : I18n.strings.cut_failed, 5000)
        }
    }
    // mpv's own step: back within 5 s of a chapter's start goes to the one before. The bar comes up to show where it
    // landed, and a toast names it.
    function stepChapter(step) {
        if (chapterList.length === 0) return
        chapterStepAt = Date.now()
        wake()
        mpv.command(["add", "chapter", step])
    }
    function chapterTitle(index) { return chapterList[index].title || I18n.strings.chapter_n.arg(index + 1) }

    function observe(name, value) {
        switch (name) {
        case "path":
            if ((value || "") === cutPath) break
            cutOpen = false
            cutPath = value || ""
            readCutMarks()
            break
        case "pause": paused = value === true; break
        case "eof-reached": eofReached = value === true; break
        case "mute": muted = value === true; break
        case "volume": volume = value || 0; break
        case "speed": speed = value || 1; break
        case "duration": duration = value || 0; readCutMarks(); break
        case "container-fps": framesPerSecond = value || 0; break
        case "track-list": trackList = value || []; break
        case "sid": subtitleTrack = value; break
        case "ab-loop-a": loopA = typeof value === "number" ? value : -1; break // "no" while not set
        case "ab-loop-b": loopB = typeof value === "number" ? value : -1; break
        case "chapter-list": chapterList = value || []; break
        case "chapter":
            if (Date.now() - chapterStepAt < 1000 && value >= 0 && value < chapterList.length) window.showToast(chapterTitle(value), 2500)
            break
        case "video-zoom": videoZoom = value || 0; break
        case "video-rotate": videoRotate = value || 0; break
        case "video-aspect-override": videoAspect = value > 0 ? value : -1; break // "no" reads 0, the old auto -1
        case "sub-delay": subDelay = value || 0; break
        case "audio-delay": audioDelay = value || 0; break
        case "current-ao": output = value || ""; break
        }
    }
    Component.onCompleted: {
        for (const name of ["path", "container-fps", "pause", "eof-reached", "mute", "volume", "speed", "duration", "track-list", "sid", "ab-loop-a", "ab-loop-b", "chapter-list", "chapter", "video-zoom", "video-rotate",
                            "video-aspect-override", "sub-delay", "audio-delay", "current-ao"]) {
            mpv.observeProperty(name)
            observe(name, mpv.observed(name))
        }
        position = mpv.observed("time-pos") || 0
        mpv.setProperty("sub-margin-y", String(subtitleMargin))
    }
    Connections {
        target: ui.mpv
        function onPropertyChanged(name, value) { ui.observe(name, value) }
        function onPlaybackRestarted() { if (seekRuns.running) { seekRuns.stop(); ui.seekOn() } }
    }
    Timer {
        running: true
        repeat: true
        interval: ui.chromeUp ? 100 : 500
        onTriggered: ui.position = ui.mpv.observed("time-pos") || 0
    }

    // Chrome hides after 1 s (PlayerSettings.barHideAfter) without mouse movement, unless paused, a popover is open or the pointer is on a
    // control; then only a 2 px progress line remains, and a blank cursor.
    property bool pointerMoving: true
    // Subtitles stand above the bar while it shows, as on YouTube: mpv puts them at the bottom, under the bar, so a
    // pause hid them. sub-margin-y counts in mpv's 720-line units; 22 is its default.
    readonly property int subtitleMargin: controlBar.visible && height > 0
                                          ? Math.max(22, Math.round((height - controlBar.y + 8) * 720 / height)) : 22
    onSubtitleMarginChanged: mpv.setProperty("sub-margin-y", String(subtitleMargin))
    // The maximize button is Windows' (non-client, for snap layouts): QML sees no hover there, WindowChrome does.
    readonly property bool overControls: controlBar.hovered || (titleBar.visible && (titleBar.hovered || ui.chrome.maximizeHovered))
                                       || (fullScreenButtons.visible && fullScreenButtons.hovered)
    readonly property bool chromeUp: forceChrome || pointerMoving || paused || popover !== "" || playlistOpen || settingsOpen || hintShown || overControls || cutOpen

    function wake() {
        pointerMoving = true
        idle.restart()
    }
    Timer {
        id: idle
        interval: PlayerSettings.barHideAfter * 1000
        running: true
        onTriggered: ui.pointerMoving = false
    }
    Connections {
        target: ui.chrome
        function onPointerMoved() { ui.wake() }
    }
    HoverHandler {
        // Qt re-sends the hover every frame while anything moves, and the video always does: only a real move counts.
        property point last
        onPointChanged: {
            if (point.position === last) return
            last = point.position
            ui.wake()
        }
    }

    GlassBackdrop {
        id: glassBackdrop
        objectName: "glassBackdrop"
        anchors.fill: parent
        source: ui.mpv
        active: ui.chromeUp || flash.shown || resumeLoader.active || ui.window.cardShown
    }
    MouseArea { // the video itself
        id: picture
        property bool pausedByClick: false
        // Dragging the picture moves the window, as in every player. The move is Windows' own (Aero Snap works from
        // here too) and swallows the release; Qt sends one when it ends, which must not count as a click.
        property point pressedAt
        property bool movedWindow: false
        // Held down without a move, a playing clip runs at the fixed speed (the G key's) until the button is up, as on
        // YouTube. That release is not a click either.
        property bool heldFast: false
        property real speedBeforeHold: 0 // above 0 while it runs fast
        function endHold() {
            hold.stop()
            if (speedBeforeHold <= 0) return
            ui.mpv.command(["set", "speed", String(speedBeforeHold)])
            ui.window.showToast(I18n.strings.speed_now.arg(Number(speedBeforeHold.toFixed(2))), 800)
            speedBeforeHold = 0
        }
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: ui.chromeUp ? Qt.ArrowCursor : Qt.BlankCursor
        Timer {
            id: hold
            interval: 500
            onTriggered: {
                if (ui.paused || ui.speed >= PlayerSettings.speedFactor) return
                picture.heldFast = true
                picture.speedBeforeHold = ui.speed
                ui.mpv.command(["set", "speed", String(PlayerSettings.speedFactor)])
                ui.window.showToast(I18n.strings.speed_now.arg(PlayerSettings.speedFactor), 3600000) // until the button is up
            }
        }
        onPressed: mouse => {
            pressedAt = Qt.point(mouse.x, mouse.y)
            movedWindow = heldFast = false
            if (mouse.button === Qt.LeftButton) hold.restart()
        }
        onReleased: endHold()
        onCanceled: endHold()
        onPositionChanged: mouse => {
            if (movedWindow || heldFast || mouse.buttons !== Qt.LeftButton || ui.fullScreen) return
            const far = Application.styleHints.startDragDistance
            if (Math.abs(mouse.x - pressedAt.x) < far && Math.abs(mouse.y - pressedAt.y) < far) return
            movedWindow = true
            hold.stop()
            ui.window.startSystemMove()
        }
        // A click that closes something, or ends the resume question, does only that.
        onClicked: mouse => {
            if (movedWindow || heldFast) return
            if (mouse.button === Qt.RightButton) {
                ui.openMenu(mouse.x, mouse.y, ui.mpv.observed("path") || "", false)
                return
            }
            const act = !ui.closeTop() && !ui.window.clickEndedQuestion() && PlayerSettings.clickPauses
            pausedByClick = act && !ui.ended // at the end a click plays again: a double-click has nothing to take back
            if (act) ui.window.togglePause()
        }
        onDoubleClicked: mouse => {
            if (mouse.button !== Qt.LeftButton) return
            if (pausedByClick) ui.mpv.command(["cycle", "pause"]) // the first click's, as on YouTube: no wait before a pause
            ui.toggleFullScreen()
        }
        onWheel: wheel => {
            ui.flashVolume()
            ui.mpv.command(["add", "volume", wheel.angleDelta.y > 0 ? 5 : -5])
        }
    }

    Rectangle { // the idle progress line
        visible: !ui.chromeUp && ui.duration > 0 && PlayerSettings.idleLine
        anchors.bottom: parent.bottom
        width: parent.width
        height: 2
        color: "#40FFFFFF"
        Rectangle {
            width: parent.width * Math.min(1, ui.position / Math.max(0.001, ui.duration))
            height: parent.height
            color: Theme.accent
        }
    }

    Loader { // under the bars, over the picture; anything opened takes its place
        id: endLoader
        anchors.fill: parent
        active: ui.ended && !ui.forceChrome && ui.popover === "" && !ui.settingsOpen && !ui.cutOpen
        // By name, not by type: most clips are closed before their end.
        onActiveChanged: if (active) setSource("EndScreen.qml", {ui: ui, areaTop: Qt.binding(() => ui.fullScreen ? 0 : titleBar.height),
                                                                 areaBottom: Qt.binding(() => controlBar.y)})
    }

    TitleBar {
        id: titleBar
        objectName: "titleBar"
        z: 2 // above settings' dimming
        visible: opacity > 0 && !ui.fullScreen
        opacity: ui.chromeUp ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.tokens.motion.base } }
        backdrop: glassBackdrop
        width: parent.width
        title: ui.mediaTitle
        chrome: ui.chrome
        window: ui.window
    }
    GlassPanel { // full screen: the name in a pill instead of the title bar
        objectName: "titlePill"
        visible: opacity > 0 && ui.fullScreen
        opacity: ui.chromeUp ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.tokens.motion.base } }
        backdrop: glassBackdrop
        x: 24
        y: 24
        width: Math.min(900, pillText.implicitWidth + 32, parent.width - 48 - fullScreenButtons.width - 12)
        height: pillText.implicitHeight + 20
        radius: 14
        shadow: false
        fillOpacity: Theme.barOpacity
        Label {
            id: pillText
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            verticalAlignment: Text.AlignVCenter
            text: ui.mediaTitle
            color: Theme.tokens.glass.text
            textSize: Theme.tokens.type.label
            font.weight: Font.DemiBold
        }
    }
    GlassPanel { // full screen: only "exit full screen" across from the name (maintainer: three buttons crowded it)
        id: fullScreenButtons
        objectName: "fullScreenButtons"
        readonly property bool hovered: buttonsHover.hovered
        visible: opacity > 0 && ui.fullScreen
        opacity: ui.chromeUp ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.tokens.motion.base } }
        backdrop: glassBackdrop
        x: parent.width - width - 24
        y: 24
        width: captionRow.width + 8
        height: 48
        radius: 14
        shadow: false
        fillOpacity: Theme.barOpacity
        HoverHandler { id: buttonsHover }
        Row {
            id: captionRow
            x: 4
            anchors.verticalCenter: parent.verticalCenter
            IconButton {
                objectName: "fullScreenExit"
                implicitWidth: 40
                implicitHeight: 40
                radius: 10
                icon: "fullscreen_exit"
                iconSize: 22
                tip: I18n.strings.exit_full_screen
                onClicked: ui.toggleFullScreen()
            }
        }
    }

    ControlBar {
        id: controlBar
        ui: ui
        readonly property real inset: flush ? 0 : ui.fullScreen ? 24 : Theme.tokens.bar.inset
        visible: opacity > 0
        opacity: ui.chromeUp && !ui.settingsOpen && !ui.cutOpen ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.tokens.motion.base } }
        x: flush ? -1 : inset
        y: parent.height - height - inset + (flush ? 1 : 0)
        width: flush ? parent.width + 2 : parent.width - 2 * inset
        height: implicitHeight
    }

    component AnchoredLoader: Loader { // above the bar, centered on a button as far as the window allows
        x: {
            if (!item) return 0
            return Math.min(ui.width - item.width - 16, Math.max(16, anchorX - item.width / 2))
        }
        y: item ? controlBar.y - item.height - 12 : 0
        property real anchorX: 0
    }
    component PopoverLoader: AnchoredLoader {
        required property string name
        readonly property bool open: ui.popover === name
        active: open
    }
    PopoverLoader {
        name: "mixer"
        anchorX: controlBar.chipCenter
        sourceComponent: MixerPopover {
            ui: player
            pointerX: controlBar.chipCenter - x - parent.x
            height: implicitHeight
        }
    }
    PopoverLoader {
        name: "quick"
        anchorX: controlBar.gearCenter
        sourceComponent: QuickSettings {
            ui: player
            pointerX: controlBar.gearCenter - x - parent.x
            height: implicitHeight
        }
    }
    PopoverLoader {
        name: "picture"
        anchorX: controlBar.gearCenter
        sourceComponent: PicturePopover {
            ui: player
            pointerX: controlBar.gearCenter - x - parent.x
            height: implicitHeight
        }
    }
    PopoverLoader {
        name: "subtitles"
        anchorX: controlBar.subtitlesCenter
        sourceComponent: SubtitlesPopover {
            ui: player
            pointerX: controlBar.subtitlesCenter - x - parent.x
            height: implicitHeight
        }
    }

    Loader { // as tall as its clips, growing up from the bar; it scrolls only when they do not fit below the title bar
        id: playlistLoader
        readonly property real highest: ui.fullScreen ? Theme.tokens.bar.inset : 56 // the panel's top edge, at most
        readonly property real wide: Math.min(ui.width - 2 * Theme.tokens.bar.inset, 360 * (Theme.textSizes.playlist || Theme.textSizes.all) / 100)
        x: ui.width - wide - Theme.tokens.bar.inset
        y: controlBar.y - 12 - (item ? item.height : 0)
        active: ui.playlistOpen
        sourceComponent: PlaylistPanel {
            ui: player
            width: playlistLoader.wide
            height: Math.min(wanted, controlBar.y - 12 - playlistLoader.highest)
        }
    }

    Loader { // clip info, in the middle
        x: item ? (ui.width - item.width) / 2 : 0
        y: item ? Math.max(16, (ui.height - item.height) / 2 - 24) : 0
        active: ui.popover === "info"
        sourceComponent: MediaInfoPanel { ui: player; height: implicitHeight }
    }
    Loader { // at the pointer, inside the window: below and right of it where it fits, else above, else as low as it
             // fits; never under the title bar
        x: item ? Math.max(8, Math.min(ui.menuAt.x, ui.width - item.width - 8)) : 0
        y: {
            if (!item) return 0
            const top = titleBar.visible ? titleBar.height + 8 : 8
            const above = ui.menuAt.y - item.height
            const wanted = ui.menuAt.y + item.height <= ui.height - 8 ? ui.menuAt.y : above >= top ? above : ui.height - 8 - item.height
            return Math.max(top, wanted)
        }
        active: ui.popover === "menu"
        sourceComponent: ContextMenu {
            ui: player
            path: player.menuPath
            forRow: player.menuForRow
            height: implicitHeight
        }
    }

    AnchoredLoader {
        anchorX: controlBar.chipCenter
        active: ui.hintShown && ui.popover === "" && !ui.settingsOpen && !ui.cutOpen
        sourceComponent: HintCard {
            ui: player
            pointerX: controlBar.chipCenter - x - parent.x
            height: implicitHeight
        }
    }
    AnchoredLoader {
        anchorX: controlBar.chipCenter
        active: ui.noSound && ui.chromeUp && ui.popover === "" && !ui.settingsOpen && !ui.cutOpen && !ui.hintShown
        sourceComponent: NoSoundCard {
            objectName: "noSoundCard"
            ui: player
            title: I18n.strings.no_sound_title
            body: I18n.strings.no_sound_body
            way: I18n.strings.turn_all_on
            onTaken: MixerController.setAllEnabled(true)
            pointerX: controlBar.chipCenter - x - parent.x
            height: implicitHeight
        }
    }
    AnchoredLoader {
        anchorX: controlBar.chipCenter
        active: ui.noDevice && ui.chromeUp && ui.popover === "" && !ui.settingsOpen && !ui.cutOpen && !ui.hintShown
        sourceComponent: NoSoundCard {
            objectName: "noDeviceCard"
            ui: player
            title: I18n.strings.no_device_title
            body: I18n.strings.no_device_body
            way: I18n.strings.no_device_use
            onTaken: ui.window.playOnDefaultDevice()
            pointerX: controlBar.chipCenter - x - parent.x
            height: implicitHeight
        }
    }
    Loader {
        id: resumeLoader
        x: Theme.tokens.bar.inset
        y: item ? controlBar.y - item.height - 12 : 0
        active: !!ui.window.resumeOffer && !ui.settingsOpen
        sourceComponent: ResumeCard {
            ui: player
            height: implicitHeight
        }
    }

    Loader {
        id: settings
        z: 1
        anchors.fill: parent
        active: ui.settingsOpen
        asynchronous: true // built in steps between frames: built at once, it froze the playing video for ~850 ms
        // By name, not by type: its parts import QtQuick.Shapes, and most launches never open settings.
        onActiveChanged: if (active) setSource("SettingsOverlay.qml", {ui: ui})
    }

    Loader {
        id: cutLoader
        z: 1 // below the title bar
        anchors.fill: parent
        active: ui.cutOpen
        onActiveChanged: if (active) setSource("CutScreen.qml", {ui: ui})
    }

    VolumeFlash {
        id: flash
        z: 2
        volume: ui.volume
        maxVolume: PlayerSettings.volumeMax
        backdrop: glassBackdrop
        anchors.horizontalCenter: parent.horizontalCenter
        y: 64
    }
    ArrowSweep { id: sweep }
}
