#!/bin/sh
set -eu
compiler=$1
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
printf 'module checks;\n' > "$work/kyoto.mod"
cat > "$work/main.kyo" <<'EOF'
function narrow() -> i32 { return 2147483648; }
function main() -> i64 {
    val maximum = 9223372036854775807;
    val minimum = -9223372036854775808;
    if (maximum <= minimum || minimum >= maximum) { return 1; }
    if (0 && (1 / 0)) { return 2; }
    if (!(1 || (1 / 0))) { return 3; }
    if ((0 - 11) % 4 != 0 - 3) { return 4; }
    var total = 0;
    for (i64 i in 0..5) {
        if (i == 2) { continue; }
        if (i == 4) { break; }
        total = total + i;
    }
    if (total != 4) { return 5; }
    var byte: u8 = 256;
    if (byte != 0) { return 6; }
    if (narrow() != 0 - 2147483648) { return 7; }
    var count = 0;
    for (i64 i in 0..5) { count = count + 1; }
    if (count != 5) { return 8; }
    for (i64 i in 5..0 step 2) { count = count + i; }
    if (count != 14) { return 9; }
    for (i64 i in 5..5) { return 10; }
    return 0;
}
EOF
"$compiler" build "$work/main.kyo" -o "$work/program"
set +e
"$work/program"
status=$?
set -e
if [ "$status" -ne 0 ]; then echo "language program returned $status" >&2; exit 1; fi
printf 'function main() -> i64 { return 9223372036854775809; }\n' > "$work/invalid.kyo"
if "$compiler" check "$work/invalid.kyo" > "$work/error"; then exit 1; fi
grep -q 'integer literal out of i64 range' "$work/error"
printf 'function main() { break; }\n' > "$work/invalid.kyo"
if "$compiler" check "$work/invalid.kyo" > "$work/error"; then exit 1; fi
grep -q 'break outside loop' "$work/error"
printf 'function main() -> i64 { return "text" + 1; }\n' > "$work/invalid.kyo"
if "$compiler" check "$work/invalid.kyo" > "$work/error"; then exit 1; fi
grep -q 'invalid operands for binary operator' "$work/error"
