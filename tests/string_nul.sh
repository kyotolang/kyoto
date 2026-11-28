#!/bin/sh
set -eu

compiler=$1
work=$(mktemp -d)
trap 'rm -f "$work/program"; rmdir "$work"' EXIT
"$compiler" build examples/string_nul.kyo -o "$work/program"
bytes=$("$work/program" | od -An -tx1 | tr -d ' \n')
[ "$bytes" = '410042' ]
