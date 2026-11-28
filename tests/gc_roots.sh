#!/bin/sh
set -eu

compiler=$1
work=$(mktemp -d)
trap 'rm -f "$work/program" "$work/output" "$work/expected"; rmdir "$work"' EXIT

"$compiler" build examples/gc_roots.kyo -o "$work/program"
"$work/program" > "$work/output"
printf 'global OK\nargument OK\ntemporary OK\nregister OK\n' > "$work/expected"
cmp "$work/expected" "$work/output"
