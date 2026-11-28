#!/bin/sh
set -eu
compiler=$1
work=$(mktemp -d)
trap 'rm -f "$work/program"; rmdir "$work"' EXIT
"$compiler" build examples/primitive_print.kyo -o "$work/program"
[ "$("$work/program")" = '42|0|-123|7|255|42' ]
