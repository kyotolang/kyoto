#!/bin/sh
set -eu
compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"$compiler" build "$root/tests/basic_types.kyo" -o "$work/program"
"$work/program"
