# Code map of EchoPlay 2 (`app/`)

What depends on what, and why the odd parts are odd. Each file's first comment says what the file is for; this page only says how
they hang together. Change it in the same commit that makes it wrong.

## Who talks to whom

```
main.cpp ── SingleInstance (one player per user) ── Services (creates and wires every singleton)
   └─ Main.qml ── MpvItem (libmpv: picture, events, commands)
        ├─ PlayerUi.qml ── bar, popovers, settings, clip screen. Reads mpv, never starts it
        └─ singletons from Services: MixerController, PlayerSettings, ClipBin, CutSaver, ...
```

- **QML shows, C++ decides.** A rule that can be wrong (limits, names, what a graph looks like) is in C++ with a unit test.
- **Only `Main.qml` sets up mpv.** `MixerController` and `PlayerSettings` say what is wanted; `Main.qml` hands it over.
- **Hidden players** (`CutSaver`, `Thumbnailer`, `SoundWave`, `SilenceCheck`, `SizeTrial`) have an mpv of their own. None touches the one that plays.
- **What is saved:** `state.json` (`AppState`: choices), `resume.json` (`ResumeStore`), `cuts.json` (`CutMarks`), `deleted-clips.json` (`ClipBin`).
  A file that cannot be read is never written over: `CutMarks` and `ClipBin` put a damaged one aside as `.bad`.

## Rules that must not break

| Rule | Where it is kept | Test |
|---|---|---|
| A recording is never deleted or changed; only clips EchoPlay made go to the bin | `ClipBin`, `CutSaver::giveNames` | `tst_clipbin`, `tst_cutsaver` |
| Nothing is erased for good without a question | `SettingsContent.limitBin`, `ClipBin::wouldErase` | `deletedClipsAreNotErasedUnasked` |
| A clip is there whole, or it says what is missing | `CutSaver::stepDone`, `CutSaver::looked` | `damagedRecording`, `nothingMissing` |
| Changing a volume never stops the video | `Mixer::live`, `SoundLevels` | `volumesDoNotStopTheVideo` |
| One player at a time; another file leaves the window as it is | `SingleInstance::takeOver`, `WindowChrome::bringToFront` | `twoAtTheSameMoment`, `secondFileKeepsTheWindow` |

## Why is it like that?

- **Volumes are not in the sound graph, and no mpv command sets them.** mpv builds its filters anew for a changed graph (the picture stops)
  and forgets a command's value at every jump. So small filters inside the program itself read them (`SoundLevels`).
- **`Mixer::output` and `Mixer::live` are two graphs.** The first has the volumes written in: clips are made with it. The second is the player's.
- **The boost works on a copy of the mix.** It reads 7 s ahead; a new volume must not wait for that.
- **`QWindow::show()` is never used to bring the window forward.** On Windows it is `showNormal()`: it leaves full screen.
- **The tracks are taken in mpv's `on_preloaded` hook** (`MpvItem::takeEvents`), not from the observed `track-list`: that can still be the last file's.
- **The player's screen is loaded by name, late.** Naming a type in `Main.qml` would load it before the first picture.

## Adding something

1. A choice that lasts: `AppState` (load, save, check), then `PlayerSettings`, then a row in `SettingsContent.qml`.
2. Words: a key in every file of `app/lang/`. `tst_i18n` compares English and Turkish; elsewhere a missing key shows the English words.
3. A test that fails without it: `app/tests/` for rules, `tst_e2e.cpp` for what a user does. New e2e cases run by themselves in `tools/e2e-parts.sh`.
4. Compare the sound when a graph changes: `tools/sound-compare.sh`.
