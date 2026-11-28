#!/bin/sh
set -eu

compiler=$1
source_root=$2
work=$(mktemp -d)
trap 'rm -f "$work/program" "$work/program.s" "$work/program.o" "$work/out.s" "$work/error"; rmdir "$work"' EXIT

"$compiler" build "$source_root/tests/bindings_valid.kyo" -o "$work/program"
[ "$("$work/program")" = "bindings work" ]

if (cd "$work" && "$compiler" "$source_root/tests/val_reassign.kyo" > /dev/null 2> "$work/error"); then
    echo "val reassignment unexpectedly compiled" >&2
    exit 1
fi
grep -q "cannot reassign val 'answer'" "$work/error"

if (cd "$work" && "$compiler" "$source_root/tests/print_pointer.kyo" > /dev/null 2> "$work/error"); then
    echo "pointer argument to io::print unexpectedly compiled" >&2
    exit 1
fi
grep -q "expects string, got \*u8" "$work/error"
