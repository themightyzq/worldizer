#!/bin/bash
# Makes Worldizer's two macOS release zips and checks every program inside them can still run.
#
#   Scripts/package_macos_release.sh <artefacts-Release-dir> <out-dir>
#   Scripts/package_macos_release.sh --verify <zip>...
#
# Why: a zip made the wrong way (for example from a CI artifact) drops the Unix "executable"
# flag, and an app or plugin inside it then cannot start (Unravel v1.6.0; audit X4). ditto keeps
# the flags; the check reads each zip's own listing so a bad zip is caught before it is published.
# The asset names and layout are the ones the ZQ SFX Hub installer expects
# (ZQSFX_AudioTools/installer/products.txt: Worldizer-VST3-macOS.zip and
# Worldizer-macOS-AU-Standalone.zip, with the app at */Standalone/Worldizer.app).
# The zips hold whatever bundles you give it: sign and notarise first
# (../JUCENotarizationTool/sign_and_notarize.sh), then package.
set -euo pipefail

verify() {
  local bad=0 zip
  for zip in "$@"; do
    if [ ! -f "$zip" ]; then echo "FAIL $zip: no such file"; bad=1; continue; fi
    local programs=0 broken=0 line mode path
    # zipinfo -l: mode is the first column, the path the last.
    while IFS= read -r line; do
      mode="${line%% *}"
      path="${line##* }"
      case "$path" in
        __MACOSX/*|*/._*) ;; # macOS metadata side-files (extended attributes), not programs
        */Contents/MacOS/*)
          case "$mode" in
            -*) programs=$((programs + 1))
                if [ "${mode:3:1}" != "x" ]; then
                  echo "FAIL $zip: $path is not executable ($mode)"; broken=1
                fi ;;
          esac ;;
      esac
    done < <(zipinfo -l "$zip" 2>/dev/null)
    if [ "$programs" -eq 0 ]; then echo "FAIL $zip: no program (Contents/MacOS/...) inside"; broken=1; fi
    if [ "$broken" -eq 0 ]; then echo "ok   $zip: $programs program(s) executable"; else bad=1; fi
  done
  return "$bad"
}

if [ "${1:-}" = "--verify" ]; then
  shift
  [ "$#" -gt 0 ] || { echo "usage: $0 --verify <zip>..."; exit 2; }
  verify "$@"
  exit $?
fi

[ "$#" -eq 2 ] || { echo "usage: $0 <artefacts-Release-dir> <out-dir> | --verify <zip>..."; exit 2; }
src="$1"; out="$2"
for b in VST3/Worldizer.vst3 AU/Worldizer.component Standalone/Worldizer.app; do
  [ -d "$src/$b" ] || { echo "missing $src/$b"; exit 1; }
done
mkdir -p "$out"
vst3_zip="$out/Worldizer-VST3-macOS.zip"
rest_zip="$out/Worldizer-macOS-AU-Standalone.zip"
for z in "$vst3_zip" "$rest_zip"; do
  [ ! -e "$z" ] || { echo "$z already exists: choose an empty out-dir"; exit 1; }
done

stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
ditto "$src/AU/Worldizer.component" "$stage/AU/Worldizer.component"
ditto "$src/Standalone/Worldizer.app" "$stage/Standalone/Worldizer.app"

ditto -c -k --keepParent "$src/VST3/Worldizer.vst3" "$vst3_zip"
ditto -c -k "$stage" "$rest_zip"

verify "$vst3_zip" "$rest_zip"
echo "made $vst3_zip and $rest_zip (unsigned unless the bundles were signed first)"
