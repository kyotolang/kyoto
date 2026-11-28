#!/bin/sh
set -eu

compiler=$1
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
printf 'module test;\n' > "$work/kyoto.mod"
printf 'function main() {\n}\n' > "$work/empty.kyo"
printf 'function main() {\n    return;\n}\n' > "$work/early.kyo"
printf 'function main() -> i64 {\n    return 7;\n}\n' > "$work/value.kyo"

"$compiler" run "$work/empty.kyo"
"$compiler" run "$work/early.kyo"
"$compiler" build "$work/empty.kyo" -o "$work/empty"
"$compiler" build "$work/early.kyo" -o "$work/early"
"$compiler" build "$work/value.kyo" -o "$work/value"
"$work/empty"
"$work/early"
set +e
"$work/value"
status=$?
set -e
[ "$status" -eq 7 ]
