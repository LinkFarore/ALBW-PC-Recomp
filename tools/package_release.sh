#!/usr/bin/env bash
# Builds the Windows release zip from a finished build.
#   tools/package_release.sh BUILD_DIR [OUT_DIR]
# The zip holds the program and its notices only: no game data.  Players add
# their own dump on first run.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
build=$1
out=${2:-$repo/dist}
version=$(sed -n 's/^project(albw_recomp VERSION \([0-9.]*\).*/\1/p' "$repo/CMakeLists.txt")
name=ALBW-PC-Recomp-v$version-windows-x64
stage=$out/$name
rm -rf "$stage" && mkdir -p "$stage/licenses" "$stage/save"
llvm-strip-18 -o "$stage/albw.exe" "$build/albw.exe"
cp "$build/albw.exe" "$out/$name-unstripped.exe"   # keep: crash reports are read against it
cp "$repo/config/"albw-*.process.json "$stage/"
sed 's/$/\r/' "$repo/packaging/README-windows.txt" > "$stage/README.txt"
cp "$repo/LICENSE" "$stage/LICENSE.txt"
cp "$repo/THIRD_PARTY_NOTICES.md" "$repo/CHANGELOG.md" "$stage/"
cp "$repo/licenses/"* "$stage/licenses/"
cp "$repo/runtime/third_party/imgui/LICENSE.txt" "$stage/licenses/imgui-LICENSE.txt"
cp "$repo/runtime/third_party/fonts/LICENSE-Roboto.txt" "$stage/licenses/"
cp "$repo/runtime/third_party/fonts/LICENSE-RocknRollOne.txt" "$stage/licenses/"
cp "$repo/runtime/third_party/fonts/LICENSE-ReggaeOne.txt" "$stage/licenses/"
printf '@echo off\r\ncd /d "%%~dp0"\r\necho Playing through the main features by itself; this takes about 10 minutes.\r\necho The report opens when it is done.\r\nalbw.exe --selftest\r\n' > "$stage/Run self-test.bat"
(cd "$out" && rm -f "$name.zip" && zip -qr9 "$name.zip" "$name")
ls -l "$out/$name.zip"
