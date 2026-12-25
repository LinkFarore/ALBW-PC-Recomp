#!/usr/bin/env bash
# Builds the release archive from a finished build: the Windows zip from a
# cross build (albw.exe), the Linux tar.gz from a native one (albw).
#   tools/package_release.sh BUILD_DIR [OUT_DIR]
# The zip holds the program and its notices only: no game data.  Players add
# their own dump on first run.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
build=$1
out=${2:-$repo/dist}
# A test build takes its update feed from an environment variable: never ship one.
if grep -q '^ALBW_TEST_HOOKS:BOOL=ON' "$build/CMakeCache.txt" 2>/dev/null; then
    echo "error: $build was configured with ALBW_TEST_HOOKS=ON (a test build); reconfigure with OFF" >&2
    exit 1
fi
version=$(sed -n 's/^project(albw_recomp VERSION \([0-9.]*\).*/\1/p' "$repo/CMakeLists.txt")
# Windows (albw.exe, a cross build) or Linux (albw, a native build).
if [ -f "$build/albw.exe" ]; then platform=windows; else platform=linux; fi
name=ALBW-PC-Recomp-v$version-$platform-x64
stage=$out/$name
rm -rf "$stage" && mkdir -p "$stage/licenses" "$stage/save"
cp "$repo/config/"albw-*.process.json "$stage/"
cp "$repo/THIRD_PARTY_NOTICES.md" "$repo/CHANGELOG.md" "$repo/recomplauncher.json" "$stage/"
cp "$repo/licenses/"* "$stage/licenses/"
cp "$repo/runtime/third_party/imgui/LICENSE.txt" "$stage/licenses/imgui-LICENSE.txt"
cp "$repo/runtime/third_party/fonts/LICENSE-Roboto.txt" "$stage/licenses/"
cp "$repo/runtime/third_party/fonts/LICENSE-RocknRollOne.txt" "$stage/licenses/"
cp "$repo/runtime/third_party/fonts/LICENSE-ReggaeOne.txt" "$stage/licenses/"
# Where each game function lies in the program, so a crash report in albw.log
# names the game functions on the stack (made from the unstripped build).
if [ $platform = windows ]; then program="$build/albw.exe"; else program="$build/albw"; fi
python3 "$repo/tools/make_function_map.py" "$program" "$stage/albw-functions.map"
if [ $platform = windows ]; then
    llvm-strip-18 -o "$stage/albw.exe" "$build/albw.exe"
    cp "$build/albw.exe" "$out/$name-unstripped.exe"   # keep: crash reports are read against it
    sed 's/$/\r/' "$repo/packaging/README-windows.txt" > "$stage/README.txt"
    cp "$repo/LICENSE" "$stage/LICENSE.txt"
    printf '@echo off\r\ncd /d "%%~dp0"\r\necho Playing through the main features by itself; this takes about 10 minutes.\r\necho The report opens when it is done.\r\nalbw.exe --selftest\r\n' > "$stage/Run self-test.bat"
    (cd "$out" && rm -f "$name.zip" && zip -qr9 "$name.zip" "$name")
    ls -l "$out/$name.zip"
else
    llvm-strip-18 -o "$stage/albw" "$build/albw"
    chmod +x "$stage/albw"
    cp "$build/albw" "$out/$name-unstripped"   # keep: crash reports are read against it
    cp "$repo/packaging/README-linux.txt" "$stage/README.txt"
    cp "$repo/LICENSE" "$stage/LICENSE.txt"
    printf '#!/bin/sh\ncd "$(dirname "$0")"\necho "Playing through the main features by itself; this takes about 10 minutes."\necho "The report opens when it is done."\nexec ./albw --selftest\n' > "$stage/run-self-test.sh"
    chmod +x "$stage/run-self-test.sh"
    # tar keeps the programs executable (a zip from here may not).
    (cd "$out" && rm -f "$name.tar.gz" && tar -czf "$name.tar.gz" "$name")
    ls -l "$out/$name.tar.gz"
fi
