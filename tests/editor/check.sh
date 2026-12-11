#!/bin/sh
set -eu
compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

"$compiler" check "$root/tests/editor/valid.kyo" >valid.json
test ! -s valid.json
test ! -e out.s
test ! -e a.out

if "$compiler" check "$root/tests/type_return.kyo" >error.json; then
    echo 'invalid return passed check' >&2
    exit 1
fi
first_line_bytes=$(head -n 1 "$root/tests/type_return.kyo" | wc -c)
grep -F '"start":{"line":2,"column":12,"offset":'"$((first_line_bytes + 11))"'}' error.json >/dev/null
grep -F '"end":{"line":2,"column":19,"offset":'"$((first_line_bytes + 18))"'}' error.json >/dev/null
grep -F '"message":"return expects i64, got string' error.json >/dev/null

if "$compiler" check "$root/tests/editor/import_error.kyo" >import.json; then
    echo 'invalid imported module passed check' >&2
    exit 1
fi
grep -F '"path":"'"$root"'/tests/editor/imported_error.kyo"' import.json >/dev/null
grep -F '"start":{"line":2,"column":12' import.json >/dev/null

printf 'function main() -> i64 { return "wrong"; }\n' |
    "$compiler" check --stdin "$root/tests/editor/valid.kyo" >stdin.json && {
        echo 'invalid stdin text passed check' >&2
        exit 1
    }
grep -F '"path":"'"$root"'/tests/editor/valid.kyo"' stdin.json >/dev/null
grep -F '"start":{"line":1,"column":33' stdin.json >/dev/null

"$compiler" check "$root/tests/editor/valid.kyo" --stdin <"$root/tests/editor/valid.kyo" >stdin_valid.json
test ! -s stdin_valid.json

printf 'function main() -> i64 { return missing; }\n' |
    "$compiler" check --stdin "$root/tests/editor/valid.kyo" >unknown.json && {
        echo 'unknown symbol passed check' >&2
        exit 1
    }
grep -F '"start":{"line":1,"column":33,"offset":32}' unknown.json >/dev/null
grep -F '"end":{"line":1,"column":40,"offset":39}' unknown.json >/dev/null

printf '/* missing' |
    "$compiler" check --stdin "$root/tests/editor/valid.kyo" >comment.json && {
        echo 'unterminated comment passed check' >&2
        exit 1
    }
grep -F '"start":{"line":1,"column":1,"offset":0}' comment.json >/dev/null
grep -F '"end":{"line":1,"column":11,"offset":10}' comment.json >/dev/null

printf 'unsafe function main() -> i64 { return syscall(); }\n' |
    "$compiler" check --stdin "$root/tests/editor/valid.kyo" >syscall.json && {
        echo 'invalid syscall passed check' >&2
        exit 1
    }
grep -F '"message":"syscall expects 1..7 arguments"' syscall.json >/dev/null

if "$compiler" check "$root/tests/editor/multiple_errors.kyo" >multiple.json; then
    echo 'multiple errors passed check' >&2
    exit 1
fi
test "$(wc -l <multiple.json)" -eq 4
grep -F '"start":{"line":2,' multiple.json >/dev/null
grep -F '"start":{"line":3,' multiple.json >/dev/null
grep -F '"start":{"line":7,' multiple.json >/dev/null
grep -F '"start":{"line":8,' multiple.json >/dev/null
if grep -F 'duplicate function' multiple.json >/dev/null; then
    echo 'failed declaration leaked its symbol' >&2
    exit 1
fi

if "$compiler" check "$root/tests/editor/recover_incomplete.kyo" >incomplete.json; then
    echo 'incomplete source passed check' >&2
    exit 1
fi
test "$(wc -l <incomplete.json)" -eq 2
grep -F '"start":{"line":2,' incomplete.json >/dev/null
grep -F '"start":{"line":3,' incomplete.json >/dev/null

if "$compiler" check "$root/tests/editor/import_and_error.kyo" >both.json; then
    echo 'invalid imported and root modules passed check' >&2
    exit 1
fi
test "$(wc -l <both.json)" -eq 2
grep -F '"path":"'"$root"'/tests/editor/imported_error.kyo"' both.json >/dev/null
grep -F '"path":"'"$root"'/tests/editor/import_and_error.kyo"' both.json >/dev/null

"$compiler" symbols "$root/tests/editor/imports.kyo" >symbols.json
grep -F '"kind":"declaration","name":"kyoto__tests__editor__imported_math__double","label":"double"' symbols.json |
    grep -F '"start":{"line":1,"column":10,"offset":9},"end":{"line":1,"column":16,"offset":15}' >/dev/null
grep -F '"kind":"reference","name":"kyoto__tests__editor__imported_math__double"' symbols.json |
    grep -F '"usage":{"path":"'"$root"'/tests/editor/imports.kyo","start":{"line":6,"column":9' |
    grep -F '"definition":{"path":"'"$root"'/tests/editor/imported_math.kyo","start":{"line":1,"column":10' >/dev/null
grep -F '"kind":"declaration","name":"data","label":"data","symbol":"field","type":"*u8","private":true' symbols.json >/dev/null

if "$compiler" symbols "$root/tests/editor/multiple_errors.kyo" >recovered_symbols.json; then
    echo 'invalid source passed symbols' >&2
    exit 1
fi
grep -F '"kind":"declaration","name":"broken","label":"broken","symbol":"function"' recovered_symbols.json |
    grep -F '"start":{"line":8,"column":10' >/dev/null
test ! -e out.s
test ! -e a.out
