#!/bin/sh
set -eu

compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -f "$work/program" "$work/program.s" "$work/program.o" "$work/program.gc.o" "$work/error" "$work/out.s"; rmdir "$work"' EXIT

"$compiler" build examples/unsafe_demo.kyo -o "$work/program"
[ "$("$work/program")" = 'unsafe works' ]

check_error() {
    source=$1
    expected=$2
    if (cd "$work" && "$compiler" "$root/tests/$source.kyo" > /dev/null 2> "$work/error"); then
        echo "$source unexpectedly compiled" >&2
        exit 1
    fi
    grep -Fq "$expected" "$work/error"
}

check_error unsafe_alloc 'alloc requires unsafe'
check_error unsafe_syscall 'syscall requires unsafe'
check_error unsafe_index 'pointer indexing requires unsafe'
check_error unsafe_pointer_arithmetic 'pointer arithmetic requires unsafe'
check_error unsafe_call 'call to unsafe function std__unsafe__mem__mem_set requires unsafe'
check_error private_field 'field length is private'
check_error private_literal 'field data is private'
check_error private_assignment 'field length is private'
check_error private_buffer 'field data is private'
