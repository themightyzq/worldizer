#!/bin/bash
# Version gate (fast tier): the version in CMakeLists.txt (what hosts and the About box show) must
# also be the version in Source/Shared/Constants.h, a "## [x.y.z]" heading in CHANGELOG.md, and a
# mention in README.md. A release that bumps one and forgets the others fails here.
# Usage: Tools/version_gate.sh [project-root]   (default: this script's project). Exit 0 = agree.
set -u
root="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
fail=0
bad() { echo "version gate: $1"; fail=1; }

v=$(sed -n 's/^project(Worldizer VERSION \([0-9][0-9.]*\)).*/\1/p' "$root/CMakeLists.txt")
[ -n "$v" ] || { echo "version gate: no project(Worldizer VERSION x.y.z) in CMakeLists.txt"; exit 1; }

consts="$root/Source/Shared/Constants.h"
cs=$(sed -n 's/.*kVersionString *= *"\([^"]*\)".*/\1/p' "$consts")
[ "$cs" = "$v" ] || bad "Constants.h kVersionString is \"$cs\", CMakeLists.txt says $v"
IFS=. read -r maj min pat <<<"$v"
for part in "Major:$maj" "Minor:$min" "Patch:$pat"; do
  name="${part%%:*}"; want="${part#*:}"
  got=$(sed -n "s/.*kVersion$name *= *\([0-9]*\);.*/\1/p" "$consts")
  [ "$got" = "$want" ] || bad "Constants.h kVersion$name is \"$got\", expected $want"
done

grep -qF "## [$v]" "$root/CHANGELOG.md" 2>/dev/null || bad "CHANGELOG.md has no \"## [$v]\" heading"
# Whole version only: 0.0.12 must not be satisfied by 0.0.120, 10.0.12 or 0.0.12.1.
ve=$(printf '%s' "$v" | sed 's/\./\\./g')
grep -qE "(^|[^0-9.])$ve([^0-9.]|\.([^0-9]|$)|$)" "$root/README.md" 2>/dev/null || bad "README.md never mentions $v"

if [ "$fail" -ne 0 ]; then exit 1; fi
echo "version gate: $v agrees in CMakeLists.txt, Constants.h, CHANGELOG.md and README.md"
