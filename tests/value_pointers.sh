#!/bin/sh
set -eu
compiler=$1
root=$2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
printf 'module check;\n' > "$work/kyoto.mod"
"$compiler" build "$root/tests/value_pointers.kyo" -o "$work/program" 2> "$work/warning"
grep -q 'warning: both value and pointer receivers define identity' "$work/warning"
"$work/program"
cat > "$work/invalid.kyo" <<'EOF'
struct value { count: i64; }
function main() { *value pointer; }
EOF
if "$compiler" check "$work/invalid.kyo" > "$work/error"; then exit 1; fi
grep -q 'managed pointer.*needs an initializer' "$work/error"
