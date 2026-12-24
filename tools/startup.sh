#!/usr/bin/env bash
# What a double-click on a clip looks like, stage by stage: starts the built player RUNS times (muted, ~1 s each) and
# prints, in ms from the process's creation: shown = the window exists, paint = the loading screen is on it, fonts = Qt
# has read the installed fonts, render = mpv's renderer, video = the clip plays. A window opens and closes per run.
# Usage: [RUNS=3] [EXE=path/EchoPlay.exe] bash tools/startup.sh [clip]     Logs: .out/startup/
set -euo pipefail
cd "$(dirname "$0")/.."
. .out/devenv.sh
EXE="${EXE:-.out/build-v2/EchoPlay.exe}"
CLIP="${1:-.out/e2e/two-tracks-60s.mp4}"
[ -x "$EXE" ] && [ -f "$CLIP" ] || { echo "Needs $EXE (tools/check.sh v2) and $CLIP (tools/e2e.sh makes it)"; exit 3; }
mkdir -p .out/startup
printf '%-5s' run; printf '%8s' shown paint fonts render video; echo
for r in $(seq 1 "${RUNS:-3}"); do
  log=".out/startup/run$r.log"
  rm -f "$log"
  timeout 30 "$EXE" --bench 1 --log-file "$(cygpath -w "$PWD/$log")" "$(cygpath -w "$(realpath "$CLIP")")" > /dev/null 2>&1 || true
  line=$(grep -o 'STARTUP {.*' "$log" | head -1)
  printf '%-5s' "$r"
  for k in shown_ms paint_ms fonts_ms render_ms process_ms; do
    v=$(grep -o "\"$k\":[0-9]*" <<< "$line" | cut -d: -f2 || true)
    printf '%8s' "${v:--}"
  done
  echo
done
