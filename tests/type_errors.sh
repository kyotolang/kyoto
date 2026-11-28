#!/bin/sh
set -eu

compiler=$1
source_root=$2
work=$(mktemp -d)
trap 'rm -f "$work/out.s" "$work/error"; rmdir "$work"' EXIT

check_error() {
    source=$1
    expected=$2
    if (cd "$work" && "$compiler" "$source_root/tests/$source.kyo" > /dev/null 2> "$work/error"); then
        echo "$source unexpectedly compiled" >&2
        exit 1
    fi
    grep -Fq "$expected" "$work/error"
}

check_error type_index 'assignment to bytes[] expects u8, got string on line 3'
check_error type_index_type 'index for bytes expects i64, got string on line 3'
check_error type_index_read 'index expects i64, got string on line 3'
check_error type_field 'assignment to field count expects i64, got string on line 4'
check_error type_literal 'field count expects i64, got string on line 3'
check_error type_return 'return expects i64, got string on line 2'
check_error type_string_binding "initializer for 'text' expects string, got i64 on line 2"
