#!/bin/sh
set -eu

compiler=$1
work=$(mktemp -d)
trap 'rm -f "$work/program" "$work/program.s" "$work/program.o" "$work/program.gc.o"; rmdir "$work"' EXIT

"$compiler" build examples/safe_bytes.kyo -o "$work/program"
[ "$("$work/program")" = 'safe bytes work' ]
