#!/bin/sh
set -eu

compiler=$1
work=$(mktemp -d)
trap 'rm -f "$work/program" "$work/error"; rmdir "$work"' EXIT

"$compiler" build tests/gc_oom.kyo -o "$work/program"
if "$work/program" 2> "$work/error"; then
    echo 'allocation failure unexpectedly succeeded' >&2
    exit 1
else
    status=$?
fi
[ "$status" -eq 1 ]
grep -Fxq 'Kyoto: out of memory' "$work/error"
