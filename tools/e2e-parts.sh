#!/usr/bin/env bash
# All end-to-end cases in three parts at once, each with a folder and a hidden desktop of its own: ~2.5 min instead of ~6.
# Cases that depend on each other stay together in C, and so does every new case until it is named in A or B.
# Usage: bash tools/e2e-parts.sh          Needs: tools/check.sh v2 (builds tst_e2e), and one run of tools/e2e.sh (makes the clips).
# Output: .out/e2e/par{A,B,C}.txt. A failure under this load may pass alone: tools/e2e.sh <case>. Exit: 0 = passed.
cd "$(dirname "$0")/.." || exit 3
. .out/devenv.sh || exit 3
BUILD="${BUILD:-.out/build-v2}"
clip="$PWD/.out/e2e/two-tracks-60s.mp4" hdr="$PWD/.out/e2e/edge/hdr10-1000nits.mp4"
[ -x "$BUILD/tst_e2e.exe" ] && [ -f "$clip" ] && [ -f "$hdr" ] || { echo "needs tools/check.sh v2 and one run of tools/e2e.sh"; exit 3; }
A="updateCardOnStartScreen endOfVideo noJumpWhenASoundIsSwitched volumesDoNotStopTheVideo loadingScreen buttonsBeforeTheFonts startScreenRests startScreen popoversAndSettings updateFromGitHub whatsNewInTheLanguage resumeQuestion playlist contextMenu"
B="notices pictureAdjust upsideDown subtitlesAndSync mediaInfo videoWithoutSound soundWithoutPicture trackLabels chapters copyFrameAndTaskbar hdrFrame soundsAndSize cutKeysLeavingDeleting markAndShare boostAndCleaningWithManySounds"
# Only measured or made with a recording of one's own, never part of the check.
ASKED="jumpsAndLeavingAreQuick saveScreenLoad soundWrittenOut"
C=""
for name in $("$BUILD/tst_e2e.exe" -functions | tr -d '\r()'); do
  case " $A $B $ASKED " in *" $name "*) ;; *) C="$C $name" ;; esac
done
for p in A B C; do
  mkdir -p ".out/e2e/par$p"; rm -f ".out/e2e/par$p.txt"
  ( ECHOPLAY_E2E_CLIP="$clip" ECHOPLAY_E2E_HDR="$hdr" ECHOPLAY_E2E_DIR="$PWD/.out/e2e/par$p" \
      python tools/hidden-desktop.py --timeout 540 "$BUILD/tst_e2e.exe" ${!p} -o ".out/e2e/par$p.txt,txt" 2> /dev/null; echo $? > ".out/e2e/par$p.rc" ) &
done
wait
failed=0
for p in A B C; do [ "$(cat ".out/e2e/par$p.rc")" = 0 ] || { echo "part $p: exit $(cat ".out/e2e/par$p.rc")"; failed=1; }; done
grep -hE '^(FAIL!|XFAIL|SKIP)|Loc:|Actual|Expected|^Totals' .out/e2e/par{A,B,C}.txt
[ $failed -eq 0 ] && echo "E2E: passed" || echo "E2E: FAILED"
exit $failed
