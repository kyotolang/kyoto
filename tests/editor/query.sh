#!/bin/sh
set -eu
compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

"$compiler" query definition "$root/tests/editor/imports.kyo" 6 18 >definition.json
grep -F '"kind":"definition","location":{"path":"'"$root"'/tests/editor/imported_math.kyo","start":{"line":1,"column":10' definition.json >/dev/null

"$compiler" query definition "$root/tests/editor/imports.kyo" 5 1 >keyword_definition.json
grep -Fx '{"kind":"no_result","query":"definition"}' keyword_definition.json >/dev/null
"$compiler" query definition "$root/tests/editor/imports.kyo" 5 11 >main_definition.json
grep -F '"path":"'"$root"'/tests/editor/imports.kyo","start":{"line":5,"column":10' main_definition.json >/dev/null

"$compiler" query hover "$root/tests/editor/imports.kyo" 6 18 >hover.json
grep -F '"kind":"hover","label":"double","symbol":"function","type":"i64"' hover.json >/dev/null
grep -F '"parameters":[{"name":"value","type":"i64"}]' hover.json >/dev/null

"$compiler" query hover "$root/tests/editor/valid.kyo" 20 19 >unsafe.json
grep -F '"label":"mem_set","symbol":"function","type":"*u8","unsafe":true' unsafe.json >/dev/null

"$compiler" query complete "$root/tests/editor/imports.kyo" 6 18 >alias.json
grep -F '"kind":"completion","label":"double"' alias.json >/dev/null

"$compiler" query complete "$root/examples/structs.kyo" 15 11 >fields.json
grep -F '"kind":"completion","label":"left","symbol":"field"' fields.json >/dev/null
grep -F '"kind":"completion","label":"right","symbol":"field"' fields.json >/dev/null

"$compiler" query definition "$root/examples/structs.kyo" 15 13 >field_definition.json
grep -F '"path":"'"$root"'/examples/structs.kyo","start":{"line":6,"column":5' field_definition.json >/dev/null

"$compiler" query complete "$root/tests/private_field.kyo" 3 17 >private.json
if grep -F '"kind":"completion","label":"length"' private.json >/dev/null; then
    echo 'private field appeared in completion' >&2
    exit 1
fi

"$compiler" query complete "$root/tests/editor/query_scope.kyo" 4 12 >scope.json
grep -F '"kind":"completion","label":"visible"' scope.json >/dev/null
grep -F '"kind":"completion","label":"foo__bar"' scope.json >/dev/null
if grep -F '"kind":"completion","label":"hidden"' scope.json >/dev/null; then
    echo 'local from another function appeared in completion' >&2
    exit 1
fi

printf 'import std::io;\nfunction main() -> i64 {\n    io::\n}\n' |
    "$compiler" query complete "$root/tests/editor/valid.kyo" 3 9 --stdin >unsaved.json
grep -F '"kind":"completion","label":"print"' unsaved.json >/dev/null

"$compiler" query complete "$root/tests/editor/incomplete.kyo" 3 1 >incomplete.json
grep -F '"start":{"line":1,"column":11' incomplete.json >/dev/null
grep -F '"message":"module name expected after :: on line 1"' incomplete.json >/dev/null
grep -F '"kind":"completion","label":"function","symbol":"keyword"' incomplete.json >/dev/null
test ! -e out.s
test ! -e a.out
