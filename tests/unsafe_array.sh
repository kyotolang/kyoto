#!/bin/sh
set -eu
compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"$compiler" build "$root/tests/unsafe_array.kyo" -o "$work/program"
"$work/program"
printf 'function main() -> i64 { val xs = array<i64>(2); return 0; }\n' > "$work/invalid.kyo"
printf 'module invalid;\n' > "$work/kyoto.mod"
if "$compiler" check "$work/invalid.kyo" > "$work/error"; then exit 1; fi
grep -q 'array construction requires unsafe' "$work/error"
