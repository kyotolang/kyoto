#!/bin/sh
set -eu
compiler=$1
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
printf 'module methods;\n' > "$work/kyoto.mod"
cat > "$work/item.kyo" <<'EOF'
struct item { private count: i64; }
function make(value: i64) -> item { return item{count: value}; }
private function (object: item) secret() -> i64 { return object.count; }
function (object: item) read() -> i64 { return object.secret(); }
function (object: *item) increment() { object.count = object.count + 1; }
EOF
cat > "$work/main.kyo" <<'EOF'
import methods::item;
function main() -> i64 {
    val value = item::make(4);
    value.increment();
    return value.read() - 5;
}
EOF
"$compiler" build "$work/main.kyo" -o "$work/program" 2> "$work/warning"
grep -q 'warning: mixed value and pointer receivers for methods__item' "$work/warning"
"$work/program"
cat > "$work/invalid.kyo" <<'EOF'
import methods::item;
function main() -> i64 { val value = item::make(4); return value.secret(); }
EOF
if "$compiler" check "$work/invalid.kyo" > "$work/error"; then exit 1; fi
grep -q 'method secret is private' "$work/error"
cat > "$work/dupe.kyo" <<'EOF'
struct other { value: i64; }
function (x: other) same() -> i64 { return x.value; }
function (y: *other) same() -> i64 { return y.value; }
EOF
"$compiler" check "$work/dupe.kyo" 2> "$work/warning"
grep -q 'warning: both value and pointer receivers define same' "$work/warning"
