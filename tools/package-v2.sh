#!/usr/bin/env bash
# Builds the v2 Windows installer: a Release build, `cmake --install` into a clean stage, checks on the staged
# app, then Inno Setup. Output: installer/windows/v2/Output/EchoPlay-Setup.exe
# Checks: the staged EchoPlay.exe starts with Windows' own PATH only (no Qt, no MinGW, no libmpv elsewhere),
# then plays a generated clip and saves a screenshot of its window (--shot-at; a window shows for ~2 s);
# the app and the setup carry the publisher's name with its Turkish letters.
# The setup itself is NOT run here: it would replace the EchoPlay (v1) installed on this machine (same AppId).
# NO_WINDOW=1 skips the clip check, which opens a window: then run the "clean install" workflow on the draft release, it
# plays a clip there.
# Usage: [VERSION=2.0.0] [NO_WINDOW=1] bash tools/package-v2.sh    (default 0.0.0-dev: a dev build never checks for updates)
# Needs: tools/setup-dev.sh done, Inno Setup 6 (ISCC; default: per-user install). Log: .out/package-v2.log
set -euo pipefail
cd "$(dirname "$0")/.."
. .out/devenv.sh
VERSION="${VERSION:-0.0.0-dev}"
BUILD=.out/build-v2-package
STAGE=installer/windows/v2/stage
LOG=.out/package-v2.log
ISCC="${ISCC:-$LOCALAPPDATA/Programs/Inno Setup 6/ISCC.exe}"
[ -x "$ISCC" ] || { echo "Inno Setup not found: $ISCC (set ISCC=...)"; exit 3; }

# The What's new card speaks the user's language only with this version's notes in the language files.
[ "$VERSION" = 0.0.0-dev ] || grep -q "\"notes_for\": \"$VERSION\"" app/lang/en.json \
  || echo "NOTE: app/lang/*.json have no notes for $VERSION (notes_for, notes): What's new will be in English only"

echo "build ($VERSION)"
cmake -S app -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DECHOPLAY_VERSION="$VERSION" > "$LOG" 2>&1
# Qt scans the QML files' imports once and never again (its build rule depends on the scanner only), and the
# deploy step stages what that list names: a module imported later was left out of the stage. Scan every time.
rm -f "$BUILD/.qt/qml_imports/echoplay_build.cmake"
cmake --build "$BUILD" --target echoplay >> "$LOG" 2>&1
rm -rf "$STAGE"
cmake --install "$BUILD" --prefix "$PWD/$STAGE" >> "$LOG" 2>&1 # Qt's deploy step needs an absolute path

echo "check the staged app without the dev PATH"
clean() { env -i PATH="/c/Windows/System32:/c/Windows" SYSTEMROOT='C:\Windows' SYSTEMDRIVE='C:' \
  USERNAME="$USERNAME" LOCALAPPDATA="$LOCALAPPDATA" APPDATA="$APPDATA" USERPROFILE="$USERPROFILE" "$@"; }
# Every module a QML file imports must be staged: a missing one shows only when that screen loads (the start
# screen stayed black once, with QtQuick.Shapes missing, while the clip check below passed).
for module in $(grep -hoE '^import Qt[A-Za-z.]+' app/qml/*.qml | cut -d' ' -f2 | sort -u); do
  [ -f "$STAGE/qml/${module//.//}/qmldir" ] || { echo "FAIL: QML module $module is not in the stage"; exit 1; }
done
echo "  ok    every imported QML module is staged"
cmp -s "$STAGE/libmpv-2.dll" "$MPV_DIR/libmpv-2.dll" || { echo "FAIL: the stage has another libmpv than tools/setup-dev.sh chose"; exit 1; }
clean "$STAGE/EchoPlay.exe" --smoke
if [ -z "${NO_WINDOW:-}" ]; then
mkdir -p .out/package
clip=.out/package/clip.mp4
[ -f "$clip" ] || ffmpeg -v error -f lavfi -i testsrc2=size=1280x720:rate=30 -t 3 -c:v libx264 -preset ultrafast \
  -pix_fmt yuv420p "$clip"
shot=.out/package/shot.png
rm -f "$shot"
clean "$STAGE/EchoPlay.exe" --shot-at 1 --shot-out "$(cygpath -m "$PWD/$shot")" "$(cygpath -m "$PWD/$clip")" || true
size=$(stat -c %s "$shot" 2>/dev/null || echo 0)
[ "$size" -gt 20000 ] || { echo "FAIL: the staged app did not render the clip ($shot: $size bytes)"; exit 1; }
echo "  ok    staged app played the clip ($shot, $size bytes)"
else
  echo "  --    the clip check was skipped (NO_WINDOW)"
fi

# Memory while playing, on the invisible desktop. 3: this PC has no recordings to measure with.
EXE="$STAGE/EchoPlay.exe" python tools/ram.py --check > .out/ram.txt 2>&1 && ram=0 || ram=$?
sed 's/^/  /' .out/ram.txt
[ $ram -ne 1 ] || { echo "FAIL: EchoPlay uses more memory than it may (tools/ram.py)"; exit 1; }

echo "installer"
# MSYS_NO_PATHCONV: Git Bash would turn the /Q and /D switches into paths.
MSYS_NO_PATHCONV=1 "$ISCC" /Q /DMyAppVersion="$VERSION" /DMyFileVersion="${VERSION%%-*}" installer/windows/v2/EchoPlay.iss >> "$LOG" 2>&1
setup=installer/windows/v2/Output/EchoPlay-Setup.exe
# Both compilers (windres, Inno Setup) must keep the Turkish letters of the publisher's name whatever the build PC's
# code page is. Compared as code points inside PowerShell, so no console code page is in the way either. Trimmed:
# Inno Setup pads its version strings with spaces.
for f in "$STAGE/EchoPlay.exe" "$setup"; do
  same=$(powershell.exe -NoProfile -Command "(Get-Item '$(cygpath -w "$PWD/$f")').VersionInfo.CompanyName.Trim() -ceq ('H' + [char]0xFC + 'seyin Can ' + [char]0xC7 + 'ALTI')" | tr -d '\r')
  [ "$same" = True ] || { echo "FAIL: the publisher's name in $f is not \"Hüseyin Can ÇALTI\""; exit 1; }
done
echo "  ok    the publisher's name in the app and the setup"
echo "PACKAGE: $setup ($(du -h "$setup" | cut -f1), staged app $(du -sh "$STAGE" | cut -f1)). Log: $LOG"
