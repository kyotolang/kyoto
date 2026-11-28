#!/bin/sh
set -eu

compiler=$1
work=$(mktemp -d)
trap 'rm -f "$work/program"; rmdir "$work"' EXIT

"$compiler" build examples/stdlib_demo.kyo -o "$work/program"
output=$("$work/program")
[ "$output" = "Kyoto stdlib works" ]

symbols=$(nm "$work/program")
printf '%s\n' "$symbols" | grep -q ' T std__io__print$'
printf '%s\n' "$symbols" | grep -q ' T std__io__write$'
! printf '%s\n' "$symbols" | grep -q ' T std__string__strlen$'
! printf '%s\n' "$symbols" | grep -q ' T std__io__exit$'
! printf '%s\n' "$symbols" | grep -q ' T std__string__strcmp$'
