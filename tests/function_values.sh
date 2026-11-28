#!/bin/sh
set -eu
compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"$compiler" build "$root/tests/function_values.kyo" -o "$work/program"
"$work/program"
