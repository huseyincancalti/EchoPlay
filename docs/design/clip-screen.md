# The clip screen: why it looks as it does

Written 2026-12-27, after the maintainer found 2.3.0's first version confusing: "someone who knows nothing about computers must
understand it"; often needed things stay in front, the rest is hidden, no function is removed.

## What others do
Read on their help pages (2026-12-27): Clipchamp, iPhone Photos, QuickTime, YouTube Studio, Steam Game Recording, Medal, Outplayed,
LosslessCut, CapCut's guide.
- One strip with a handle at both ends (iPhone, QuickTime, YouTube); buttons or keys that set the start and end at the current moment
  (Steam's "Start / End Clip", LosslessCut's I and O); zoom for long recordings (Clipchamp, Medal).
- None of the pages read shows a plain "from the beginning" or "to the end" button. We have both.
- Known trouble: split-then-delete leaves gaps; an export that starts earlier than chosen (LosslessCut's keyframes); a timeline
  that moves or lags by itself (Steam's forum).

## The rules we took
1. **One strip.** The whole recording; the orange part is what is kept. The strip shows less of it only when the clip would be too
   small to take hold of, or when someone zooms: then, and only then, a thin overview says where that is.
2. **One row, in the order of time** (natural mapping, nngroup.com/articles/natural-mappings): From the beginning, Start here, play,
   End here, To the end. The two that every clip needs are the big orange ones.
3. **See it before it happens.** Pointing at a button draws the result on the strip and says it in one sentence; after a click the
   same place says what was done, and Undo has its word on it (visibility of system status).
4. **Never refuse.** "Start here" after the end moves the clip there, as long as it was.
5. **Every drag has a click** (WCAG 2.5.7): edges by the buttons, by the time, by single frames.
6. **One hidden layer, with a name** (progressive disclosure, nngroup.com/articles/progressive-disclosure): "Fine tuning" holds single
   frames, typed times, zoom, the sounds, removing all marks. Open or closed is remembered.
7. **Words, not signs alone; plain verbs.** "Save clips", not "Render"; "Start here", not "In point".
8. **Big targets:** the row is 58 px high, an edge can be caught 22 px around its handle, the clip's tag 8 px around it.

## How it is checked
- `tst_e2e cutScreen`, `cutScreenSizes`, `cutScreenAnyRecording`, `textSizes`.
- Someone who has never seen it: `tst_e2e driven` (ECHOPLAY_E2E_DRIVE) lets an AI model use the real player by pictures and mouse only.
  That is no replacement for a person who is new to it.

## Marking while watching, and getting a clip out (2026-12-28)
Read or seen: Steam, Medal, Outplayed, OBS, SteelSeries Moments, CleanShot X, IINA #681, LosslessCut's docs.
- **One key, one button, no question.** `B` marks and the video plays on: no name, no dialog. The clip has the length set on the clip
  screen (20 s at first), three quarters of it before the press: one presses after it happened.
- **Marks that meet become one clip**, so pressing again during a long moment makes it longer instead of making a second half.
- **Said and shown:** a notice with the clip's times and Undo, a white line under the seek bar, the number on the clips button.
- **A saved clip is a file, and acts like one:** its row can be dragged into a chat or a folder, or copied. Always a copy: the
  file stays where it was saved. The context menu copies the playing recording or a playlist row the same way.
- Not done on purpose: automatic highlights, accounts, uploads, a gallery that scans folders.
- **Mark, save, watch on, mark again:** the next save writes only what is new and says so; the saved ones come along with one click.

## Saving (2026-12-29)
Three working mock-ups were shown (goal first, big preview, one sentence); the maintainer took "goal first" and changed it.
- **One question, three answers.** "Keep it raw" is big and chosen from the start; "Adjust the sound" and "Share" lie smaller beneath it.
  Each brings its own controls and no others. What belongs together is set together: a size limit always means one sound.
- **See and hear it first.** The preview is the player's own video drawn a second time, with the sound the file will have. It costs next to
  nothing (4K60: 7 % of a core, plain playing 5 %).
- **No promise about the picture, a trial.** With a size limit, two seconds of the clip are written for real and shown beside the recording.
- **Raw means raw:** no level, no limiter, no noise removal; every sound kept unless switched off.
- **Deleting does not erase.** The clip moves into a folder one can see and open, and the row says where. Limits are the user's to set.
- No chips that repeat what the choices already say ("1 video, good picture, one sound"): taken out at the maintainer's word.
- A first-time look by an AI model found "Clean" unclear (now "Remove noise") and "montage" unknown to a novice.
