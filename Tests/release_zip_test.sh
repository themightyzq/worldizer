#!/bin/bash
# ReleaseZipTest: Scripts/package_macos_release.sh makes the two macOS zips with every program
# still executable, and its --verify refuses a zip whose program lost the flag. Uses fake bundles
# in a temp folder; builds nothing. Exit 0 = pass.
set -u
script="$(cd "$(dirname "$0")/.." && pwd)/Scripts/package_macos_release.sh"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
fail=0
check() { if eval "$2"; then echo "  PASS: $1"; else echo "  FAIL: $1"; fail=1; fi; }

fake() { # fake <bundle dir>
  mkdir -p "$1/Contents/MacOS"
  printf '#!/bin/sh\n' > "$1/Contents/MacOS/Worldizer"
  chmod 755 "$1/Contents/MacOS/Worldizer"
  printf 'plist' > "$1/Contents/Info.plist"
}
art="$tmp/Release"
fake "$art/VST3/Worldizer.vst3"; fake "$art/AU/Worldizer.component"; fake "$art/Standalone/Worldizer.app"

"$script" "$art" "$tmp/out" > "$tmp/log" 2>&1; rc=$?
check "the script makes the zips (exit 0)" '[ $rc -eq 0 ]'
check "both zips exist" '[ -f "$tmp/out/Worldizer-VST3-macOS.zip" ] && [ -f "$tmp/out/Worldizer-macOS-AU-Standalone.zip" ]'

ditto -x -k "$tmp/out/Worldizer-VST3-macOS.zip" "$tmp/u1"
ditto -x -k "$tmp/out/Worldizer-macOS-AU-Standalone.zip" "$tmp/u2"
check "VST3 zip: Worldizer.vst3 at the root, program executable" '[ -x "$tmp/u1/Worldizer.vst3/Contents/MacOS/Worldizer" ]'
check "AU zip: AU/Worldizer.component, program executable" '[ -x "$tmp/u2/AU/Worldizer.component/Contents/MacOS/Worldizer" ]'
check "AU zip: Standalone/Worldizer.app, program executable" '[ -x "$tmp/u2/Standalone/Worldizer.app/Contents/MacOS/Worldizer" ]'

bad="$tmp/bad/Worldizer.vst3"
fake "$bad"; chmod 644 "$bad/Contents/MacOS/Worldizer"
ditto -c -k --keepParent "$bad" "$tmp/bad.zip"
"$script" --verify "$tmp/bad.zip" > "$tmp/badlog" 2>&1; rc=$?
check "--verify refuses a zip whose program lost its executable flag" '[ $rc -ne 0 ]'
check "--verify names the broken program" 'grep -q "Contents/MacOS/Worldizer is not executable" "$tmp/badlog"'

"$script" "$art" "$tmp/out" > /dev/null 2>&1; rc=$?
check "refuses to overwrite zips that already exist" '[ $rc -ne 0 ]'

if [ "$fail" -ne 0 ]; then echo "ReleaseZipTest: FAIL"; exit 1; fi
echo "ReleaseZipTest: PASS"
