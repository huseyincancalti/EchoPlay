#!/usr/bin/env bash
# End-to-end check of the v2 player: opens the real player window on a generated two-track clip, presses the
# keys a user would (mixer Ctrl+1/2/3, volume, pause, speed, seek, full screen, double-click), checks what mpv
# does and what is saved, then starts the player again and checks that the mixer and volume came back.
# Then EchoPlay.exe plays a video-only and an audio-only clip for 3 s each (its bench mode): files without
# one of the two take other paths through the startup sequence in Main.qml, and each must reach playback.
# Muted, about 30 s. A window appears (briefly full screen); it needs no quiet screen: the synthetic input
# goes to the test window only, not to the OS, and real wheel/key input that reaches the window is dropped.
# On Windows it all runs on a desktop of its own (tools/hidden-desktop.py): nothing shows on the maintainer's screen. Not the
# two cases that need the real taskbar and pointer; VISIBLE=1 runs in the open, as before.
# Usage: [VISIBLE=1] bash tools/e2e.sh [case...]          Needs: bash tools/check.sh v2 (builds tst_e2e and EchoPlay).
# Output: .out/e2e/result.txt; state files and mpv logs of the last run in .out/e2e/run/, edge clip logs in
# .out/e2e/edge/
# Exit: 0 = passed, 1 = a check failed, 3 = could not run
cd "$(dirname "$0")/.." || exit 3
. .out/devenv.sh || exit 3
BUILD="${BUILD:-.out/build-v2}" # another build, to try another libmpv
[ -x "$BUILD/tst_e2e.exe" ] || { echo "tst_e2e not built: run bash tools/check.sh v2"; exit 3; }
mkdir -p .out/e2e/edge
hidden() { if [ -n "$VISIBLE" ]; then "$@"; else python tools/hidden-desktop.py --timeout "${E2E_TIMEOUT:-600}" "$@"; fi; }
clip=.out/e2e/two-tracks-60s.mp4 # 60 s: resume keeps 15 s .. duration-20 s
if [ ! -f "$clip" ]; then
  ffmpeg -v error -f lavfi -i testsrc2=size=1280x720:rate=60 -f lavfi -i sine=frequency=440 \
    -f lavfi -i sine=frequency=880 -t 60 -map 0:v -map 1:a -map 2:a -c:v libx264 -preset ultrafast \
    -pix_fmt yuv420p -c:a aac -metadata:s:a:0 title="System sounds" -metadata:s:a:1 title="Microphone" "$clip" \
    || { echo "ffmpeg could not make the test clip"; exit 3; }
fi
edge=.out/e2e/edge
[ -f $edge/video-only.mp4 ] || ffmpeg -v error -f lavfi -i testsrc2=size=1280x720:rate=60 -t 10 -c:v libx264 \
  -preset ultrafast -pix_fmt yuv420p $edge/video-only.mp4 || { echo "ffmpeg could not make the edge clips"; exit 3; }
[ -f $edge/audio-only.m4a ] || ffmpeg -v error -f lavfi -i sine=frequency=440 -t 10 -c:a aac $edge/audio-only.m4a \
  || { echo "ffmpeg could not make the edge clips"; exit 3; }

# HDR10 (PQ, BT.2020, 10-bit), SDR white coded as 1000 nits: Copy frame and F1 must keep the screen's tone mapping.
hdr=$edge/hdr10-1000nits.mp4
[ -f $hdr ] || ffmpeg -v error -f lavfi -i testsrc2=size=1280x720:rate=30 -t 6 -vf "format=gbrpf32le,zscale=tin=709:pin=709:t=linear:p=709,zscale=tin=linear:pin=709:p=2020:t=smpte2084:npl=1000:m=2020_ncl:r=limited,format=yuv420p10le" -c:v libx265 -preset ultrafast -x265-params log-level=error -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc $hdr || { echo "ffmpeg could not make the HDR clip"; exit 3; }

rm -f .out/e2e/result.txt # an old one must not pass for this run
# Qt Test prints nothing to a redirected stdout here (Qt 6.10 MinGW): results go to a file.
ECHOPLAY_E2E_CLIP="$(pwd)/$clip" ECHOPLAY_E2E_HDR="$(pwd)/$hdr" ECHOPLAY_E2E_DIR="$(pwd)/.out/e2e/run" hidden "$BUILD"/tst_e2e.exe "$@" -o .out/e2e/result.txt,txt
code=$?
grep -E "^(PASS|FAIL!|XFAIL|SKIP|QINFO)|^ +(Actual|Expected|Loc)|^Totals" .out/e2e/result.txt
failed=0
[ $code -eq 0 ] || failed=1
[ $# -eq 0 ] || exit $failed # single cases: no edge clips

for name in video-only.mp4 audio-only.m4a; do
  log="$(pwd)/$edge/$name.log"
  rm -f "$log"
  E2E_TIMEOUT=60 hidden "$BUILD"/EchoPlay.exe --bench 3 --log-file "$log" "$(pwd)/$edge/$name"
  played=$(grep -o '"playback-time":[0-9.]*' "$log" 2>/dev/null | cut -d: -f2)
  # On the hidden desktop every frame waits for a screen that is not there: it plays, but slower.
  if awk -v t="${played:-0}" -v least="${VISIBLE:+2}" 'BEGIN { exit !(t > (least ? least : 0.5)) }'; then
    echo "PASS   : $name played ${played:0:4} s of 3"
  else
    echo "FAIL!  : $name played ${played:-0} s of 3 (log: $edge/$name.log)"
    failed=1
  fi
done

[ $failed -eq 0 ] && echo "E2E: passed" || echo "E2E: FAILED. Full result: .out/e2e/result.txt, edge logs: $edge/"
exit $failed
