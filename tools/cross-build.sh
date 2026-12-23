#!/bin/bash
# Builds the Windows app, portable zip and installer on Linux.
# Needs: python3 with `pip install ziglang`, cmake, ninja, git, zip, nsis, mingw-w64 (windres), imagemagick.
# usage: tools/cross-build.sh [work folder]
set -euo pipefail
SRC=$(cd "$(dirname "$0")/.." && pwd)
WORK=${1:-$SRC/build-cross}
VERSION=$(sed -n 's/^project(LoomStudio VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")
mkdir -p "$WORK/bin" "$SRC/dist"

for t in "zcc cc -target x86_64-windows-gnu" "zcxx c++ -target x86_64-windows-gnu" "zar ar" "zranlib ranlib"; do
    printf '#!/bin/sh\nexec python3 -m ziglang %s "$@"\n' "${t#* }" > "$WORK/bin/${t%% *}"
    chmod +x "$WORK/bin/${t%% *}"
done
# windres wants a C preprocessor under this name.
printf '#!/bin/sh\nexec python3 -m ziglang cc -target x86_64-windows-gnu "$@"\n' > "$WORK/bin/x86_64-w64-mingw32-gcc"
chmod +x "$WORK/bin/x86_64-w64-mingw32-gcc"
export PATH="$WORK/bin:$PATH"

JUCE=${LOOM_JUCE_MINGW:-$WORK/JUCE}
if [ ! -d "$JUCE" ]; then
    git clone --depth 1 --branch 8.0.10 https://github.com/juce-framework/JUCE.git "$JUCE"
    git -C "$JUCE" apply --ignore-whitespace "$SRC/cmake/juce-mingw.patch"
fi
ASIO=${LOOM_ASIO:-$WORK/asio}
[ -d "$ASIO" ] || git clone --depth 1 https://github.com/audiosdk/asio.git "$ASIO"

cmake -S "$SRC" -B "$WORK/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$SRC/cmake/zig-windows.cmake" -DLOOM_JUCE_DIR="$JUCE" -DLOOM_ASIO_DIR="$ASIO"
cmake --build "$WORK/build"
"$SRC/tools/package.sh" "$WORK/build" "$VERSION"
