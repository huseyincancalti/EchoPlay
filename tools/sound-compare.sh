#!/usr/bin/env bash
# Is the player's sound the same as another build's? Both play the first minute of a recording with six choices in the mixer
# (boost, volumes, Remove noise, ...) into files, and the two are compared: every sample, and the loudness of every 0.1 s.
# Usage: bash tools/sound-compare.sh <build folder to compare with> <recording>...     (its tst_e2e must know soundWrittenOut)
# Output: a table; the sounds: .out/sound/<recording>/{old,new}/
cd "$(dirname "$0")/.." || exit 3
python=$(command -v python) # with numpy; the dev tools bring one without
. .out/devenv.sh || exit 3
old="$1"; shift
[ -x "$old/tst_e2e.exe" ] && [ $# -gt 0 ] || { sed -n 4p "$0"; exit 3; }
for recording in "$@"; do
  name=$(basename "$recording" | tr -c 'A-Za-z0-9\n' '_')
  for which in old new; do
    build=.out/build-v2; [ $which = old ] && build="$old"
    dir="$PWD/.out/sound/$name/$which"; mkdir -p "$dir/run"; rm -f "$dir"/*.wav
    ( ECHOPLAY_E2E_LOAD="$(cygpath -m "$recording")" ECHOPLAY_SOUND_OUT="$(cygpath -m "$dir")" ECHOPLAY_E2E_CLIP="$(cygpath -m "$recording")" \
        ECHOPLAY_E2E_DIR="$(cygpath -m "$dir/run")" python tools/hidden-desktop.py --timeout 200 "$build/tst_e2e.exe" soundWrittenOut -o "$dir/result.txt,txt" 2> /dev/null \
        || echo "$name, $which: $(grep -A2 FAIL "$dir/result.txt" | head -3)" ) &
  done
  wait
  "$python" tools/sound-compare.py ".out/sound/$name"
done
