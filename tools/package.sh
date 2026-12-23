#!/bin/bash
# usage: tools/package.sh <windows build folder> <version> ; writes the portable zip and the installer to dist/
set -euo pipefail
SRC=$(cd "$(dirname "$0")/.." && pwd)
# Two faults Wine hides: no manifest (the app does not start on Windows) and a console window next to the app.
EXE="$1/LoomStudio_artefacts/Release/Loom Studio.exe"
grep -aq "Microsoft.Windows.Common-Controls" "$EXE" || { echo "The manifest is missing from the exe." >&2; exit 1; }
x86_64-w64-mingw32-objdump -p "$EXE" | grep "(Windows GUI)" >/dev/null || { echo "The exe is a console program." >&2; exit 1; }
strings -el "$EXE" | grep -x "$2" >/dev/null || { echo "The exe's version is not $2. Delete LoomStudio_resources.rc in the build folder and build again." >&2; exit 1; }
STAGE=$(mktemp -d)
APP="$STAGE/Loom Studio"
mkdir -p "$APP" "$SRC/dist"
cp "$1/LoomStudio_artefacts/Release/Loom Studio.exe" "$APP/"
cp -r "$SRC/content" "$SRC/demo" "$APP/"
cp "$SRC/packaging/README.txt" "$SRC/THIRD-PARTY.txt" "$APP/"
cp "$SRC/LICENSE" "$APP/LICENSE.txt"
convert "$SRC/assets/icon.png" -define icon:auto-resize=256,64,48,32,16 "$STAGE/icon.ico"
rm -f "$SRC/dist/LoomStudio-$2-portable.zip"
(cd "$STAGE" && zip -qr9 "$SRC/dist/LoomStudio-$2-portable.zip" "Loom Studio")
makensis -V2 "-DVERSION=$2" "-DSTAGE=$APP" "-DICON=$STAGE/icon.ico" "-DOUT=$SRC/dist/LoomStudio-$2-setup.exe" "$SRC/packaging/installer.nsi"
rm -r "$STAGE"
