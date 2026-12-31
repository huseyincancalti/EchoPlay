import QtQuick
import EchoPlay

// The window, mpv's setup and the startup sequence. Everything over the video is PlayerUi.qml, loaded once the
// first frame plays, so it costs the first frame nothing.
Window {
    id: root
    width: 1280
    height: 720
    minimumWidth: 500 // Microsoft: snap layouts may not place a window whose minimum width is above ~500
    minimumHeight: 360
    flags: Qt.Window | Qt.FramelessWindowHint // WindowChrome gives Windows its frame back
    visible: false // shown once mpv opens the file (MpvItem's onCompleted)
    color: "black"
    title: mediaTitle || "EchoPlay"

    required property string file
    required property int benchSeconds
    required property bool glass
    required property bool mix
    required property string logFile
    required property bool mixToggle
    required property bool thumbScrub
    required property bool tierCycle
    required property real shotAt
    required property string shotOut
    required property var startup // main_ms, app_ms from C++; qml_ms, render_ms, process_ms added here
    required property QtObject instance // SingleInstance; null in bench and shot runs

    readonly property string mixGraph: "[aid1][aid2]amix=inputs=2:normalize=0[ao]"
    property bool unpauseOnSwap: false
    onFrameSwapped: {
        if (!painted) {
            startup.paint_ms = mpv.processAgeMs() // window first on screen
            painted = true
        }
        if (unpauseOnSwap) { unpauseOnSwap = false; mpv.setProperty("pause", false) }
        if (startup.ui_ms && !startup.usable_ms) { // a picture with the bar's keys and clicks behind it
            startup.usable_ms = mpv.processAgeMs()
            mpv.command(["print-text", "USABLE " + JSON.stringify(startup)])
            if (startup.quit) quitTimer.start()
        }
    }
    property bool tracksAreOwn: false // mpv's observed track-list is this file's: before it plays, it can be the last one's
    property bool painted: false      // the loading screen is on screen
    property bool restarted: false
    property bool videoOn: false      // the render context exists, so video can play
    property bool earlyRestart: false // the file restarted before video was on: audio only so far
    property bool endedEarly: false   // the file ended before video was on: with vid=no a file without audio
    property int endedEntry: -1       // that file's entry in mpv's playlist
    property bool replayed: false     // it ended before it played, and was opened once more. Not videoRetried: without a sound device both happen
    property bool videoRetried: false // vid=auto came after mpv had picked tracks for this file: asked once more
    property bool mixOn: mix
    property real handOverSentMs: 0 // epoch ms of a second launch whose file has not started playing yet
    property string mediaTitle: ""
    property string positionFile: ""  // the file whose time-pos can be trusted: it restarted
    property var playlist: []         // mpv's: the opened file's folder
    property var fileError: null      // {path, why}: the error screen shows
    property bool resumePending: false
    property var resumeOffer: null    // {at, savedAt}: "Resume from 1:24?" is open
    property bool keepOldSpot: false  // it was asked and Start over was not chosen: only a new spot worth saving replaces the old
    property bool updateDismissed: false // Install on close, the cross or 15 s: for this run
    property real questionEndedAt: 0  // when a click outside the card ended the resume question
    property bool speedKeyUsed: false // the next speed change came from a key: say it, as nothing else shows it with the bar down
    // Bench and screenshot runs keep the spike's fixed setup. Everything that makes the dev build a usable
    // player (v1's mixer, mpv options, volume memory) stays out of them, so the numbers stay comparable.
    readonly property bool measuring: benchSeconds > 0 || shotAt >= 0 || mix || mixToggle || thumbScrub || tierCycle

    // A second launch hands its file here (SingleInstance). An empty file only brings the window forward.
    Connections {
        target: root.instance
        function onFileRequested(file, sentMs) {
            if (file) {
                root.handOverSentMs = sentMs
                root.openPath(file)
            }
            chrome.bringToFront()
        }
    }

    // Opened paused: mpv dropped the first ~8 frames when the clock ran while Qt was still building its first
    // frames. Playback starts once the first video frame is on screen (onFrameSwapped). The property, not a loadfile
    // option: the folder playlist replaces the opened entry and that option is gone, and the first half second of the
    // clip played with no picture.
    function openFile(file) {
        mpv.setProperty("pause", true)
        mpv.command(["loadfile", file, "replace", -1, root.shotAt >= 0 ? "start=" + root.shotAt : ""])
    }
    // A file that ended before it could play (onFileEnded) plays again as its entry of the folder playlist, not by its
    // path: loaded twice with nothing played in between, mpv takes the folder playlist for a loop ("Infinite playlist
    // loading loop detected") and stops, and a video without sound never opened. No folder playlist (measuring runs):
    // the path.
    function replay(entryId) {
        const at = root.playlist.findIndex(entry => entry.id === entryId)
        if (at < 0) { root.openFile(root.file); return }
        mpv.setProperty("pause", true)
        mpv.command(["playlist-play-index", at])
    }
    // Every way of opening after the first start: the start screen, a drop, a second launch's hand-over.
    function openPath(path) {
        if (!MediaFiles.opens(path)) { toast.show(I18n.strings.only_videos, 4000); return } // what plays goes on
        if (!root.measuring) UpdateCheck.clipOpened()
        root.file = path
        root.earlyRestart = root.endedEarly = root.videoRetried = root.replayed = false
        if (root.videoOn) {
            mpv.setProperty("pause", false) // a clip opened on purpose plays, whatever the last one was doing
            mpv.command(["loadfile", path, "replace"])
        } else root.openFile(path)
    }
    function openUrl(url) {
        const path = MediaFiles.pathToOpen(url)
        if (path) root.openPath(path)
        else toast.show(I18n.strings.no_videos_in_folder)
    }
    function chooser() {
        dialogs.active = true
        return dialogs.item
    }
    function showToast(message, ms, action, run) { toast.show(message, ms, action, run) }
    function copyFiles(paths) {
        if (MediaFiles.copyFiles(paths)) toast.show(I18n.strings.file_copied, 4000)
        else toast.show(I18n.strings.file_copy_failed, 3000)
    }
    function hideToast() { toast.visible = false }
    property bool draggingOut: false // a file of ours is on its way to another program: this window does not ask for it
    // That same click is on its way to the video.
    function clickEndedQuestion() { return Date.now() - root.questionEndedAt < 1000 }
    function pickFile() { chooser().pickVideo(url => root.openUrl(url)) }
    function pickFolder() { chooser().pickFolder(url => root.openUrl(url)) }
    function pickSubtitle() { chooser().pickSubtitle(url => root.addSubtitle(url)) }
    function addSubtitle(url) { mpv.command(["sub-add", MediaFiles.localPath(url), "select"]) }
    // The clip after the one that failed, or -1. A file that fails stops playback (showError), the playlist stays.
    function nextClip() {
        const list = (playlist || []).map(entry => entry.filename.replace(/\\/g, "/"))
        const at = list.indexOf(root.fileError ? root.fileError.path.replace(/\\/g, "/") : "")
        return at >= 0 && at + 1 < list.length ? at + 1 : -1
    }
    function playNextClip() { mpv.command(["playlist-play-index", nextClip()]) }
    // The right-click menu's Delete, asked first. mpv opens files with FILE_SHARE_DELETE, so the playing one moves too;
    // then the next clip plays, or the one before the last, or the start screen comes back.
    function trashClip(path) {
        if (!MediaFiles.moveToTrash(path)) { toast.show(I18n.strings.trash_failed, 3000); return }
        toast.show(I18n.strings.trashed, 2000)
        const list = (playlist || []).map(entry => entry.filename.replace(/\\/g, "/"))
        const at = list.indexOf(path.replace(/\\/g, "/"))
        if (at < 0) return
        if (!(playlist[at].current || playlist[at].playing)) mpv.command(["playlist-remove", at])
        else if (at + 1 < list.length) mpv.command(["playlist-remove", "current"]) // mpv plays the next
        else if (at > 0) {
            mpv.command(["playlist-play-index", at - 1])
            mpv.command(["playlist-remove", at])
        } else closeFile()
    }
    // Nothing left to play.
    function closeFile() {
        mpv.command(["stop"])
        root.file = ""
        root.restarted = false
        if (!startScreen.item) startScreen.setSource("StartScreen.qml", {chrome: chrome, window: root})
    }
    function resetGeometry() {
        mpv.setProperty("video-zoom", "0")
        mpv.setProperty("video-rotate", "0")
        mpv.setProperty("video-aspect-override", "no") // -1 is deprecated (mpv's log)
    }
    function toggleOnTop() {
        PlayerSettings.alwaysOnTop = !PlayerSettings.alwaysOnTop
        toast.show(PlayerSettings.alwaysOnTop ? I18n.strings.on_top_on : I18n.strings.on_top_off, 1500)
    }
    // mpv would go on to the next clip by itself and the failure would pass unseen: it stops here, on the error screen.
    function showError(why, entryId) {
        mpv.command(["stop", "keep-playlist"])
        const entry = root.playlist.find(e => e.id === entryId)
        const path = entry ? entry.filename : root.file
        root.fileError = {path: path, why: why}
    }
    // It grows with the log: mpv writes its last line about a failure after it reports the failure, on a busy PC much later.
    function errorReportText() {
        return ErrorReport.report(root.fileError.path, root.fileError.why, mpv.recentLog, UpdateCheck.currentVersion,
                                  mpv.observed("mpv-version") || "mpv")
    }
    // Once per file, on its first restart: where it was left, by the resume setting.
    function applyResume() {
        if (!root.resumePending || root.measuring) return
        root.resumePending = false
        const path = mpv.observed("path") || ""
        root.positionFile = path
        const at = ResumeStore.position(path)
        if (at <= 0 || PlayerSettings.resumeMode === "never") return
        if (PlayerSettings.resumeMode === "always") mpv.command(["seek", at, "absolute+exact"])
        else {
            root.keepOldSpot = true
            root.resumeOffer = {at: at, savedAt: ResumeStore.savedAt(path)}
        }
    }
    function firstRestart() {
        if (root.restarted) return
        root.restarted = true
        root.startup.process_ms = mpv.processAgeMs()
        mpv.command(["print-text", "STARTUP " + JSON.stringify(root.startup)])
        if (root.shotAt >= 0) shotTimer.start()
        else if ((mpv.observed("track-list") || []).some(t => t.type === "video")) root.unpauseOnSwap = true
        else mpv.setProperty("pause", false) // no video frame to wait for: nothing may repaint the window
    }

    // Same switching order as v1's apply_audio(): lavfi-complex first, then aid.
    function setMix(on) {
        mixOn = on
        mpv.setProperty("lavfi-complex", on ? mixGraph : "")
        mpv.setProperty("aid", on ? "no" : 1)
    }

    MpvItem {
        id: mpv
        // No size, no renderer: creating it takes ~180 ms, so it waits for the window's first frame. visible: false would not
        // do, Qt creates it for a hidden item too.
        anchors.fill: root.painted ? parent : undefined
        anchors.margins: chrome.inset // maximized, part of the window is off the screen
        anchors.topMargin: chrome.inset + (ui.item ? ui.item.cutTop : 0) // the cut screen's own place for the picture
        anchors.bottomMargin: chrome.inset + (ui.item ? ui.item.cutBottom : 0)
        Component.onCompleted: {
            root.startup.qml_ms = processAgeMs()
            Object.assign(root.startup, startupMarks())
            setOption("hwdec", "auto-safe")
            setOption("scale", "lanczos")
            setOption("cscale", "lanczos")
            setOption("dscale", "mitchell")
            setOption("keep-open", "yes")
            if (root.logFile) {
                setOption("log-file", root.logFile)
                setOption("msg-level", "all=v")
            }
            if (root.mix) setOption("lavfi-complex", root.mixGraph)
            if (root.benchSeconds > 0) setOption("mute", "yes")
            if (!root.measuring) {
                // v1's mpv.conf, player side.
                setOption("autocreate-playlist", "same") // the other videos in the folder are the playlist,
                setOption("video-exts", MediaFiles.videoExtensions) // of the types EchoPlay opens (MediaFiles.cpp)
                setOption("audio-exts", MediaFiles.audioExtensions)
                setOption("directory-mode", "ignore")    // a subfolder next to them is not
                setOption("volume", String(Math.min(AppState.volume, PlayerSettings.volumeMax)))
                setOption("screenshot-format", "png")
                setOption("media-controls", "yes") // keyboards' media keys, headset buttons, Windows' media overlay
                root.appliedOptions = PlayerSettings.mpvOptions(root.file) // end of video, loudness, audio device, ...
                for (const name in root.appliedOptions) setOption(name, root.appliedOptions[name])
                root.af = root.appliedOptions.af
                MixerController.setLevelling(root.af.split(",").filter(f => !f.startsWith("@top")).join(",")) // before the file says what sounds it has
                // The last file's mix names sounds the next one may not have: that one could not be opened. mpv drops it between
                // the two, onFileStarted came too late now and then.
                setOption("reset-on-next-file", "lavfi-complex,aid")
                setOption("cache", "auto")
                setOption("demuxer-max-bytes", "256MiB")
                // Switching a sound seeks in place, and without this cache mpv lost the key frame it stood on: the video went on
                // at the next one, up to 3 s later in a recording that has few. What was read stays for that moment only.
                setOption("demuxer-seekable-cache", "yes")
                setOption("demuxer-max-back-bytes", "1MiB")
                const tier = PictureQuality.activeOptions() // a forced tier from the last session
                for (const name in tier) setOption(name, tier[name])
            }
            // Video cannot play before the render context exists: a VO that fails to start stays off for the
            // file. So mpv starts with vid=no and onRenderReady turns video on. Not a loadfile option: the folder
            // playlist replaces the opened entry, and loadfile options do not carry over to it.
            setOption("vid", "no")
            start()
            chrome.attach(root)
            if (!root.measuring) taskbar.window = root // before it shows: the taskbar button's message comes then
            observeProperty("track-list")
            // The file opens (demuxer, audio device: WASAPI alone took ~190 ms) while Qt creates the window, the
            // D3D11 device and the first frame (~600 ms before; measured 2026-10-31), instead of after them.
            if (root.file) root.openFile(root.file)
            if (root.file && !root.measuring) waitForTracks(40)
            if (!root.measuring) chrome.restorePlacement(PlayerSettings.windowPlacement)
            root.visible = true
            root.startup.shown_ms = processAgeMs()
            if (!root.measuring) {
                if (PlayerSettings.windowPlacement.maximized) chrome.toggleMaximized()
                chrome.setAlwaysOnTop(PlayerSettings.alwaysOnTop)
                // What media-controls sends. No other key ever reaches mpv: Qt has them all (root.actions).
                for (const [key, action] of [["PLAY", "set pause no"], ["PAUSE", "set pause yes"], ["PLAYPAUSE", "cycle pause"],
                                             ["STOP", "set pause yes"], ["NEXT", "playlist-next"], ["PREV", "playlist-prev"]])
                    command(["keybind", key, action])
                observeProperty("volume")
                observeProperty("media-title")
                observeProperty("speed")
                observeProperty("frame-drop-count")
                observeProperty("path")
                observeProperty("time-pos")
                observeProperty("duration")
                observeProperty("playlist")
                observeProperty("mpv-version")
                observeProperty("video-params/rotate")
            } else if (root.benchSeconds > 0) {
                // Read without blocking: a synchronous get every 100 ms can stall the render loop.
                observeProperty("frame-drop-count")
                observeProperty("playback-time")
                observeProperty("duration")
            }
        }
        onRenderReady: {
            root.startup.render_ms = processAgeMs()
            root.videoOn = true
            setProperty("vid", "auto")
            if (!root.file) return
            if (root.endedEarly) { root.replay(root.endedEntry); return } // nothing to play without video: again, with it
            // Turning video on shows its frame but sends no playback restart; a seek in place does. (While the
            // file still opens, the seek fails and the first restart comes with video anyway.)
            command(["seek", 0, "relative+exact"])
            // A file without video restarted already (audio only) and gets no second restart.
            if (root.earlyRestart && !(observed("track-list") || []).some(t => t.type === "video")) {
                root.firstRestart()
                root.applyResume()
            }
        }
        onPlaybackRestarted: {
            root.holdPeaks() // a new file: a new limiter
            if (root.handOverSentMs) {
                command(["print-text", "SECOND_OPEN " + JSON.stringify({ms: Date.now() - root.handOverSentMs})])
                root.handOverSentMs = 0
            }
            if (!root.videoOn) { root.earlyRestart = true; return } // audio only so far: onRenderReady turns video on
            // On a slow open, vid=auto can land after mpv picked tracks for the file (vid=no) and only sets the
            // option: the file has video, none plays. Ask once more for this file.
            const tracks = observed("track-list") || []
            if (!root.restarted && !root.videoRetried && tracks.some(t => t.type === "video")
                    && !tracks.some(t => t.type === "video" && t.selected)) {
                root.videoRetried = true
                setProperty("vid", "auto")
                command(["seek", 0, "relative+exact"])
                return
            }
            root.firstRestart()
            root.fileError = null
            root.applyResume()
        }
        // An error, not the folder playlist's redirect: a file without audio has nothing to play while vid=no.
        // Once video is on, the same can still happen on a slow open (tracks picked before vid=auto): open it once
        // more. Anything else is a file that cannot play.
        onFileEnded: (reason, error, entryId) => {
            if (ui.item && ui.item.ended) setProperty("pause", false) // the end paused it, not the user: the next clip plays
            if (reason !== "error") return
            if (!root.restarted && !root.videoOn) {
                if (!root.endedEarly) root.endedEntry = entryId // mpv goes on to the folder's next clip: the first one is ours
                root.endedEarly = root.replayed = true
                return
            }
            if (!root.restarted && !root.replayed) { root.replayed = true; root.replay(entryId); return }
            if (!root.measuring) root.showError(error, entryId)
        }
    }

    // The mixer (MixerController) gets mpv's tracks and hands back what to set, lavfi-complex first.
    Connections {
        target: mpv
        enabled: !root.measuring
        function onTracksKnown(tracks) { MixerController.setTrackList(tracks) }
        function onPlaybackRestarted() { root.tracksAreOwn = true }
        function onFileStarted() {
            root.tracksAreOwn = false
            MixerController.fileStarted()
            PictureQuality.fileStarted()
            ResumeStore.save() // the previous file's spot, in case EchoPlay does not close cleanly later
            mpv.setProperty("ab-loop-a", "no") // a part of the last clip means nothing in this one
            mpv.setProperty("ab-loop-b", "no")
            root.resetGeometry() // zoom, rotation and aspect are for one clip, and so is a delay
            mpv.setProperty("sub-delay", "0")
            mpv.setProperty("audio-delay", "0")
        }
        function onScreenshotFinished(saved) { toast.show(saved ? I18n.strings.shot_saved : I18n.strings.shot_failed, 2000) }
        function onFrameCopied(ok) { toast.show(ok ? I18n.strings.frame_copied : I18n.strings.frame_copy_failed, 2000) }
        function onPropertyChanged(name, value) {
            if (name === "track-list") {
                if (root.tracksAreOwn) MixerController.setTrackList(value || []) // a stream can bring a sound late
                Thumbnailer.large = (value || []).some(t => t.type === "video" && t["demux-h"] > 1440)
            }
            else if (name === "volume" && typeof value === "number") {
                AppState.volume = value
                root.holdPeaks()
            }
            else if (name === "speed" && root.speedKeyUsed) {
                root.speedKeyUsed = false
                toast.show(I18n.strings.speed_now.arg(Number((value || 1).toFixed(2))), 1500)
            }
            else if (name === "video-params/rotate") PictureQuality.rotation = value || 0
            else if (name === "media-title") root.mediaTitle = value || ""
            else if (name === "playlist") root.playlist = value || []
            else if (name === "path") { // seek-bar previews and the silent-track check follow the playing file
                if (value) {
                    root.resumePending = true
                    root.resumeOffer = null
                    root.keepOldSpot = false
                }
                Thumbnailer.file = value || ""
                SilenceCheck.file = value || ""
                root.applyPlayerSettings() // the screenshot folder can be the video's own
            }
        }
    }
    // Only what changed: writing af or audio-device again rebuilds mpv's audio chain, a short gap in the sound.
    property var appliedOptions: ({})
    // What the sound is for: "" the player, "cut" the clip screen (without the boost, which clips do not have and which reads
    // seconds ahead before every single step), "clip" as the saved clip will be (ClipPreview: only the last limiter), "drag" while the seek bar is dragged.
    property string hearing: ""
    property string af: ""
    onHearingChanged: applySound()
    function applySound() {
        const filters = (appliedOptions.af || "").split(",")
        MixerController.setBoosted(hearing !== "cut")
        MixerController.setLevelling(filters.filter(f => !f.startsWith("@top")).join(","))
        const wanted = filters.filter(f => f.startsWith("@top") || (hearing !== "clip" && hearing !== "drag" && !MixerController.levelled && (hearing === "" || !f.startsWith("dynaudnorm")))).join(",")
        if (wanted === af) return
        af = wanted
        mpv.setProperty("af", af)
        soundRebuilt.restart()
    }
    // Tells the last limiter (Mixer::Top) how much the volume adds after it. mpv's volume is cubic; 0.0625 is the limiter's lowest.
    function holdPeaks() {
        if (root.measuring || !PlayerSettings.limitPeaks) return
        const top = 0.95 / Math.max(1, Math.pow((mpv.observed("volume") || 0) / 100, 3)), limit = Math.max(0.0625, top)
        mpv.command(["af-command", "top", "limit", limit.toFixed(5)])
        mpv.command(["af-command", "top", "level_out", (top / limit).toFixed(5)])
    }
    Timer { id: soundRebuilt; interval: 200; onTriggered: root.holdPeaks() } // another mix: the filters start anew
    // Every picture on the way waits for its sound. The boost and the noise remover need up to half a second for one, so the
    // pictures came in jerks: they stay out until the bar is let go.
    function dragSeekBar() {
        if (hearing !== "" || !((appliedOptions.af || "").includes("dynaudnorm") || MixerController.tracks.some(t => t.enabled && t.clean))) return
        hearing = "drag"
        MixerController.hearPlain()
    }
    // The bar was let go: the whole sound again, at the exact place. By time-pos, not "seek": mpv holds a "seek" back for 0.3 s
    // after another change, and worked the sound out twice.
    function dropSeekBar(seconds) {
        mpv.setProperty("time-pos", seconds) // first: a sound put back seeks to where the video is
        if (hearing !== "drag") return
        hearing = ""
        MixerController.hearOwn()
    }
    // For this run: the chosen device stays chosen, for when it is plugged in again.
    function playOnDefaultDevice() {
        mpv.setProperty("audio-device", "auto")
        MixerController.startAnew()
    }
    function applyPlayerSettings() {
        const options = PlayerSettings.mpvOptions(mpv.observed("path") || root.file)
        for (const name in options) {
            if (root.appliedOptions[name] === options[name]) continue
            root.appliedOptions[name] = options[name]
            if (name !== "af") mpv.setProperty(name, options[name])
        }
        applySound()
        holdPeaks()
        // A lower maximum also pulls the volume down: mpv's volume-max only limits later changes.
        if ((mpv.observed("volume") || 0) > PlayerSettings.volumeMax) mpv.setProperty("volume", PlayerSettings.volumeMax)
        chrome.setAlwaysOnTop(PlayerSettings.alwaysOnTop)
    }
    Connections {
        target: PlayerSettings
        enabled: !root.measuring
        function onChanged() { root.applyPlayerSettings() }
    }
    Connections {
        target: MixerController
        enabled: !root.measuring
        function onOutputChanged(lavfi, aid) {
            soundRebuilt.restart()
            mpv.setProperty("lavfi-complex", lavfi)
            if (!aid) return // between two files
            mpv.setProperty("aid", aid)
            root.applySound()
        }
    }

    // Where the user is in the file, for "Resume from 1:24?" next time (v1: every 5 s and on close). Not for a file
    // still opening, whose time-pos is the previous one's; not while the question is open, or the answer would be gone.
    function rememberPosition() {
        if (root.measuring || !root.restarted || root.resumeOffer) return
        const path = mpv.observed("path") || ""
        if (path === root.positionFile) ResumeStore.update(path, mpv.observed("time-pos") || 0, mpv.observed("duration") || 0, root.keepOldSpot)
    }
    Timer {
        running: !root.measuring && root.restarted
        interval: 5000
        repeat: true
        onTriggered: root.rememberPosition()
    }
    readonly property bool cutting: !!ui.item && ui.item.cutOpen
    // Clips being written: closing waits for them, and says so. Asked again, it stops them; no half-written file stays.
    property bool leavingCut: false // asked and answered
    property bool closeWhenSaved: false
    Connections {
        target: CutSaver
        function onStateChanged() {
            Updater.setHeld(CutSaver.state === "saving")
            if (!root.closeWhenSaved || CutSaver.state === "saving") return
            root.closeWhenSaved = false
            if (CutSaver.state !== "done") return // failed: it stays and shows why
            root.leavingCut = true // whichever hears of the save first: the clips are there
            root.close()
        }
    }
    onClosing: close => {
        if (CutSaver.state === "saving" && !root.closeWhenSaved) {
            root.closeWhenSaved = true
            close.accepted = false
            toast.show(I18n.strings.cut_close_waits, 6000)
            return
        }
        const cut = ui.item ? ui.item.cutScreen : null
        if (cut && cut.unsaved && !root.leavingCut && CutSaver.state !== "saving") {
            close.accepted = false
            cut.askToLeave(() => { root.leavingCut = true; root.close() })
            return
        }
        rememberPosition()
        if (!root.measuring) PlayerSettings.windowPlacement = chrome.placement()
    }

    // Picture quality: Auto steps tiers on sustained frame drops (PictureQuality).
    Timer {
        // Minimised, Windows shows no pictures, and mpv counts each as one the graphics card was too slow for.
        running: !root.measuring && root.restarted && root.visibility !== Window.Minimized && !(ui.item && ui.item.paused)
        interval: PictureQuality.pollMs
        repeat: true
        onTriggered: PictureQuality.tick(mpv.observed("frame-drop-count") || 0)
    }
    Connections {
        target: PictureQuality
        enabled: !root.measuring
        function onApplyRequested(options) {
            for (const name in options) mpv.setProperty(name, options[name])
        }
    }

    // Deleted clips: what is too old or too much goes, well after the start and after each new one.
    function tidyClips() { ClipBin.tidy(PlayerSettings.cut.keep_days, PlayerSettings.cut.keep_gb * 1e9) }
    Timer { running: !root.measuring; interval: 20000; onTriggered: root.tidyClips() }
    Connections {
        target: ClipBin
        function onDeleted(path, id) {
            root.tidyClips()
        }
        function onRestored(path) { toast.show(I18n.strings.clip_restored, 3000) }
        function onFailed(path) { toast.show(I18n.strings.clip_not_deleted, 4000) }
    }

    WindowChrome { id: chrome }
    // Previous, play/pause and next under the taskbar thumbnail (HC Player, VLC, PotPlayer).
    readonly property int playlistIndex: playlist.findIndex(entry => entry.current)
    TaskbarButtons {
        id: taskbar
        objectName: "taskbarButtons"
        fontsReady: Theme.fontsReady
        paused: !ui.item || ui.item.paused
        hasPrevious: root.playlistIndex > 0
        hasNext: root.playlistIndex >= 0 && root.playlistIndex < root.playlist.length - 1
        tips: [I18n.strings.action_previous, paused ? I18n.strings.play : I18n.strings.pause, I18n.strings.action_next]
        onClicked: button => button === "playPause" ? root.togglePause() : mpv.command([button === "previous" ? "playlist-prev" : "playlist-next"])
    }

    // v1's default keys (main.lua KEY_ACTIONS) and the mpv defaults v1 users rely on. Settings > Shortcuts rebinds
    // them by id (PlayerSettings.shortcuts holds only what the user changed).
    readonly property var actions: [
        {id: "pause", key: "Space", run: () => root.togglePause()},
        {id: "mute", key: "M", run: () => mpv.command(["cycle", "mute"])},
        {id: "volume_up", key: "Up", run: () => root.changeVolume(5)},
        {id: "volume_down", key: "Down", run: () => root.changeVolume(-5)},
        {id: "seek_forward", key: "Right", run: () => root.seekBy(PlayerSettings.seekStep)},
        {id: "seek_back", key: "Left", run: () => root.seekBy(-PlayerSettings.seekStep)},
        {id: "seek_fine_forward", key: "Shift+Right", run: () => root.seekBy(1, true)},
        {id: "seek_fine_back", key: "Shift+Left", run: () => root.seekBy(-1, true)},
        {id: "frame_next", key: ".", run: () => mpv.command(["frame-step"])},
        {id: "frame_previous", key: ",", run: () => mpv.command(["frame-back-step"])},
        {id: "chapter_next", key: "PgUp", run: () => { if (ui.item) ui.item.stepChapter(1) }}, // mpv's own keys
        {id: "chapter_previous", key: "PgDown", run: () => { if (ui.item) ui.item.stepChapter(-1) }},
        {id: "ab_loop", key: "L", run: () => { if (ui.item) ui.item.cycleLoop() }},
        {id: "save_cut", key: "Ctrl+E", run: () => { if (ui.item) ui.item.openCut() }},
        {id: "mark_moment", key: "B", run: () => { if (ui.item) ui.item.markMoment() }},
        {id: "track_1", key: "Ctrl+1", run: () => MixerController.toggle(1)},
        {id: "track_2", key: "Ctrl+2", run: () => MixerController.toggle(2)},
        {id: "track_3", key: "Ctrl+3", run: () => MixerController.toggle(3)},
        {id: "fixed_speed", key: "G", run: () => root.changeSpeed(["set", "speed", String(PlayerSettings.toggledSpeed(mpv.observed("speed") || 1))])},
        {id: "speed_down", key: "S", run: () => root.changeSpeed(["add", "speed", -PlayerSettings.speedStep])},
        {id: "speed_up", key: "D", run: () => root.changeSpeed(["add", "speed", PlayerSettings.speedStep])},
        {id: "screenshot", key: "F1", run: () => mpv.screenshot("subtitles")},
        {id: "screenshot_video", key: "Shift+S", run: () => mpv.screenshot("video")},
        {id: "screenshot_window", key: "Ctrl+S", run: () => mpv.screenshot("window")},
        {id: "copy_frame", key: "Ctrl+C", run: () => mpv.copyFrame()}, // PotPlayer's key
        {id: "next", key: ">", run: () => mpv.command(["playlist-next"])},
        {id: "previous", key: "<", run: () => mpv.command(["playlist-prev"])},
        {id: "fullscreen", key: "F", run: () => chrome.toggleFullScreen()},
        {id: "clip_info", key: "I", run: () => { if (ui.item) ui.item.togglePopover("info") }},
        {id: "always_on_top", key: "T", run: () => root.toggleOnTop()},
    ]
    // At the end mpv holds the last frame, and unpausing there only pauses again: play means from the start.
    function togglePause() {
        if (ui.item && ui.item.ended) playAgain()
        else mpv.command(["cycle", "pause"])
    }
    function playAgain() {
        mpv.command(["seek", 0, "absolute+exact"])
        mpv.setProperty("pause", false)
    }
    function changeVolume(step) {
        if (ui.item) ui.item.flashVolume()
        mpv.command(["add", "volume", step])
    }
    function changeSpeed(change) {
        root.speedKeyUsed = true
        mpv.command(change)
    }
    function seekBy(seconds, exact) {
        root.resumeOffer = null // a seek of their own: the question is over
        if (ui.item) ui.item.sweepArrows(seconds > 0)
        mpv.command(exact ? ["seek", seconds, "relative+exact"] : ["seek", seconds])
    }
    // Application-wide (EchoPlay has one window): a key works whichever item has focus, and the end-to-end
    // test's synthetic keys arrive even while another app holds the OS focus.
    Instantiator {
        model: root.actions
        delegate: Shortcut {
            required property var modelData
            context: Qt.ApplicationShortcut
            // The cut screen has its own keys. These few mean the same there.
            enabled: root.restarted && !root.fileError && !(modelData.id.startsWith("chapter_") && ui.item && ui.item.settingsOpen) && (!root.cutting || ["mute", "volume_up", "volume_down", "fullscreen", "always_on_top"].includes(modelData.id)) // with nothing open, a key would only change what the next file opens with
            sequence: PlayerSettings.shortcuts[modelData.id] || modelData.key
            onActivated: modelData.run()
        }
    }
    // 0-9 jump to that tenth of the clip, as on YouTube. Not ten more rows in Settings > Shortcuts; a digit given to
    // an action there wins.
    Instantiator {
        model: 10
        delegate: Shortcut {
            required property int index
            context: Qt.ApplicationShortcut
            enabled: root.restarted && !root.fileError && !root.cutting && !Object.values(PlayerSettings.shortcuts).includes(String(index))
            sequence: String(index)
            onActivated: {
                root.resumeOffer = null
                mpv.command(["seek", index * 10, "absolute-percent+exact"])
            }
        }
    }
    Shortcut {
        context: Qt.ApplicationShortcut
        sequence: "Esc"
        onActivated: {
            if (ui.item && ui.item.closeTop()) return
            if (root.visibility === Window.FullScreen) chrome.toggleFullScreen()
        }
    }

    // Bench only: log when dropped frames happen (the mpv log has no per-drop line at -v), and keep a
    // running total, since mpv resets frame-drop-count whenever the audio chain is rebuilt (mixer switch).
    property int lastDrops: 0
    property int totalDrops: 0
    function countDrops() {
        const n = mpv.observed("frame-drop-count") || 0
        if (n !== lastDrops) {
            totalDrops += n > lastDrops ? n - lastDrops : n
            mpv.command(["print-text", "DROPS " + totalDrops + " at " + mpv.observed("playback-time")])
        }
        lastDrops = n
    }
    Timer {
        running: root.benchSeconds > 0
        interval: 100
        repeat: true
        onTriggered: root.countDrops()
    }

    // Bench only (--tier-cycle): a picture tier every 2 s, Ultra, Low, Normal, and again. v1 stalled 1-2 s on
    // the first switch to a tier in a fresh process (quality.lua warms them up); the second round shows the
    // cost of a repeat switch. Logs a TIER line per switch, next to the DROPS lines.
    property int tierStep: 0
    Timer {
        running: root.tierCycle && root.restarted
        interval: 2000
        repeat: true
        onTriggered: {
            const tier = ["ultra", "low", "normal"][root.tierStep++ % 3]
            const options = PictureQuality.tierOptions(tier)
            for (const name in options) mpv.setProperty(name, options[name])
            mpv.command(["print-text", "TIER " + tier + " at " + mpv.observed("playback-time")])
        }
    }

    // Bench only (--thumb-scrub): a pointer moving over the seek bar for 1 s (a preview request every 50 ms,
    // 1% of the file apart), then resting 0.5 s (the exact seek), over and over.
    property int scrubTick: 0
    property int thumbnails: 0 // pictures the hidden player delivered
    Connections {
        target: root.thumbScrub ? Thumbnailer : null
        function onImageChanged() { root.thumbnails++ }
    }
    Timer {
        running: root.thumbScrub && root.restarted
        interval: 50
        repeat: true
        onTriggered: {
            if (root.scrubTick++ % 30 >= 20) return
            Thumbnailer.file = root.file
            Thumbnailer.request((mpv.observed("duration") || 0) * (root.scrubTick % 100) / 100)
        }
    }

    Timer {
        running: root.mixToggle && root.restarted
        interval: 2000
        repeat: true
        onTriggered: root.setMix(!root.mixOn)
    }

    // Give the paused frame time to reach the window before grabbing it.
    Timer {
        id: shotTimer
        interval: 500
        onTriggered: root.contentItem.grabToImage(r => { r.saveToFile(root.shotOut); Qt.quit() })
    }

    // Bench with glass: a bar and a popover stay open, the worst case. --no-glass stays bare, for shot-compare.
    Loader {
        id: ui
        objectName: "playerUiLoader"
        anchors.fill: parent
        anchors.margins: chrome.inset
        active: root.restarted && Theme.fontsReady && (!root.measuring || root.glass)
        asynchronous: true // the video is playing by now: never stall it
        onLoaded: root.startup.ui_ms = mpv.processAgeMs()
        // By name, not by type: a type named here would load with Main.qml, before the first frame.
        onActiveChanged: if (active) setSource("PlayerUi.qml", {mpv: mpv, window: root, chrome: chrome, forceChrome: root.measuring,
                                                                mediaTitle: Qt.binding(() => root.mediaTitle)})
    }

    LoadingScreen {
        id: loadingScreen
        anchors.fill: parent
        anchors.margins: chrome.inset
        visible: !root.restarted && !root.fileError
        color: root.file ? "black" : Theme.colors.bg // under the start screen
        covered: startScreen.status === Loader.Ready
        chrome: chrome
        window: root
    }
    // Nothing open. Loaded by name, here and below, so a launch with a file never loads these or their imports.
    Loader {
        id: startScreen
        anchors.fill: parent
        anchors.margins: chrome.inset
        active: !root.restarted && Theme.fontsReady
        visible: !root.file // a file was picked: the loading screen until it plays
        Component.onCompleted: if (!root.file && !root.measuring) setSource("StartScreen.qml", {chrome: chrome, window: root})
    }
    Loader {
        id: dialogs
        active: false
        source: "OpenDialogs.qml"
    }
    DropArea {
        id: drop
        property string dragged
        property bool subtitle: false // a subtitle file over a playing clip: added to it, not opened
        anchors.fill: parent
        enabled: !root.measuring && !root.draggingOut
        keys: ["text/uri-list"]
        onEntered: drag => {
            dragged = MediaFiles.displayName(drag.urls[0])
            subtitle = root.restarted && MediaFiles.isSubtitle(drag.urls[0])
        }
        onDropped: event => {
            if (subtitle) {
                root.addSubtitle(event.urls[0])
                toast.show(I18n.strings.subtitle_added, 2000)
            } else root.openUrl(event.urls[0])
            event.accept(Qt.CopyAction)
        }
    }
    Loader {
        id: errorScreen
        anchors.fill: parent
        anchors.margins: chrome.inset
        active: !!root.fileError && Theme.fontsReady
        onActiveChanged: if (active) setSource("ErrorScreen.qml", {
            chrome: chrome, window: root,
            path: Qt.binding(() => root.fileError ? root.fileError.path : ""),
            why: Qt.binding(() => root.fileError ? root.fileError.why : "")
        })
    }
    EarlyTitleBar {
        objectName: "earlyTitleBar"
        x: chrome.inset
        y: chrome.inset
        width: parent.width - 2 * chrome.inset
        visible: !root.measuring && !ui.item && !errorScreen.item && !loadingScreen.titled
                 && !(startScreen.item && startScreen.visible) && root.visibility !== Window.FullScreen
        color: root.file ? Qt.alpha(Theme.tokens.glass.fill, 0.72) : "transparent"
        foreground: root.file ? Theme.tokens.glass.text : Theme.colors.text
        chrome: chrome
        window: root
    }
    Connections {
        target: Theme
        function onFontsReadyChanged() { root.startup.fonts_ms = mpv.processAgeMs() }
    }
    Connections {
        target: Updater
        function onQuitRequested() { root.leavingCut = true; root.close() } // the setup is running and replaces the files; the marks are kept
    }
    readonly property bool cardShown: updateNotice.active || whatsNew.active // they outlast the chrome: PlayerUi's glass stays live
    Loader { // bottom right, above the bar when there is one; not over settings, whose About has it too
        id: updateNotice
        readonly property var player: ui.item
        active: Theme.fontsReady && !root.measuring && !root.fileError && !root.updateDismissed && !root.cutting && !(player && player.settingsOpen)
                && (UpdateCheck.updateAvailable || Updater.state === "downloading" || Updater.state === "installing" || Updater.state === "failed")
        x: parent.width - chrome.inset - (item ? item.width : 0) - 16
        y: (item && player ? chrome.inset + player.bar.y - item.height - 12 : parent.height - chrome.inset - (item ? item.height : 0) - 16)
        onActiveChanged: if (active) setSource("UpdateNotice.qml", {window: root, player: Qt.binding(() => player), backdrop: Qt.binding(() => player ? player.backdrop : null)})
    }
    Loader { // after an update: what changed, in the same corner
        id: whatsNew
        readonly property var player: ui.item
        active: Theme.fontsReady && !root.measuring && !root.fileError && !updateNotice.active && !root.cutting && !(player && player.settingsOpen)
                && UpdateCheck.whatsNew !== ""
        x: parent.width - chrome.inset - (item ? item.width : 0) - 16
        y: (item && player ? chrome.inset + player.bar.y - item.height - 12 : parent.height - chrome.inset - (item ? item.height : 0) - 16)
        onActiveChanged: if (active) setSource("WhatsNewCard.qml", {player: Qt.binding(() => player), backdrop: Qt.binding(() => player ? player.backdrop : null)})
    }
    Toast {
        id: toast
        z: 1
        anchors.horizontalCenter: parent.horizontalCenter
        y: chrome.inset + Math.max(56, (ui.item ? ui.item.cutTop : 0) + 14)
    }
    Loader {
        anchors.fill: parent
        anchors.margins: chrome.inset
        active: drop.containsDrag
        onActiveChanged: if (active) setSource("DropOverlay.qml", {name: Qt.binding(() => drop.dragged), overVideo: root.restarted,
                                                                 subtitle: Qt.binding(() => drop.subtitle)})
    }
    // A click anywhere but on the resume card ends the question; the click itself still reaches what is under it.
    MouseArea {
        anchors.fill: parent
        enabled: !!root.resumeOffer
        onPressed: mouse => {
            mouse.accepted = false
            const card = ui.item ? ui.item.resumeCard : null
            if (!card || !card.contains(mapToItem(card, mouse.x, mouse.y))) {
                root.resumeOffer = null
                root.questionEndedAt = Date.now()
            }
        }
    }

    Timer {
        running: root.benchSeconds > 0
        interval: root.benchSeconds * 1000
        onTriggered: {
            const keys = ["mpv-version", "current-vo", "hwdec-current", "width", "height", "display-fps",
                          "estimated-vf-fps", "playback-time", "frame-drop-count", "decoder-frame-drop-count",
                          "vo-delayed-frame-count"]
            root.countDrops()
            const r = { glass: root.glass, mix: root.mix, "frame-drop-total": root.totalDrops, thumbnails: root.thumbnails }
            for (const k of keys) r[k] = mpv.getProperty(k)
            const line = "BENCH " + JSON.stringify(r)
            mpv.command(["print-text", line])
            console.log(line)
            quitTimer.start()
        }
    }
    Timer { id: quitTimer; interval: 300; onTriggered: Qt.quit() }
}
