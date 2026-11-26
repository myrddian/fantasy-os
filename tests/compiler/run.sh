#!/bin/sh
# Compiler test harness. Usage: sh tests/compiler/run.sh CC MONITOR
#
# programs/*.c and programs/*.HC are compiled, run on the monitor and checked. Comment lines
# (the comment must start at column 0 of its line):
#   // expect: 0xVALUE   required. The halt TOS, as hex of up to 8 digits.
#   // screen: TEXT      optional, repeatable. After the run, each TEXT must be a whole line of
#                        the text screen, in this order, others may sit between them.
# The run is `MONITOR --native out.c32n --max-clocks 50000000 --text screen.txt` and must halt.
#
# diagnostics/*.c and diagnostics/*.HC must fail to compile with exit status 1. Each
#   // error: SUBSTRING
# line names text that stderr must contain. The compiler is invoked as
#   CC -I compiler/runtime/include FILE -o out.c32n
# so later tasks find the runtime headers; sources of the runtime are located by the compiler.
set -u

cc=$1
monitor=$2
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
include="$root/compiler/runtime/include"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

passed=0
failed=0

fail() {
    echo "FAIL $1: $2" >&2
    failed=$((failed + 1))
}

# Prints the text after "// KEY: " for every such line of FILE.
directives() {
    sed -n "s|^// $1: ||p" "$2" | tr -d '\r'
}

check_screen() {
    directives screen "$1" > "$scratch/want"
    [ -s "$scratch/want" ] || return 0
    awk 'NR == FNR { want[++n] = $0; next }
         k < n && $0 == want[k + 1] { k++ }
         END { exit k != n }' "$scratch/want" "$scratch/screen.txt"
}

run_program() {
    name=$(basename "$1")
    expect=$(directives expect "$1" | head -n 1)
    case $expect in
    0x[0-9A-Fa-f] | 0x[0-9A-Fa-f][0-9A-Fa-f] | 0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | 0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f]) ;;
    *)
        fail "$name" "missing or malformed // expect: (want 0x and 1 to 8 hex digits)"
        return
        ;;
    esac
    rm -f "$scratch/out.c32n" "$scratch/screen.txt"
    if ! "$cc" -I "$include" "$1" -o "$scratch/out.c32n" 2> "$scratch/err"; then
        fail "$name" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if [ ! -f "$scratch/out.c32n" ]; then
        fail "$name" "compiler exited 0 but wrote no output"
        return
    fi
    if ! "$monitor" --native "$scratch/out.c32n" --max-clocks 50000000 \
        --text "$scratch/screen.txt" > "$scratch/run.out" 2> "$scratch/run.err"; then
        fail "$name" "run failed: $(head -n 1 "$scratch/run.err")"
        return
    fi
    want=$(printf '%08X' "$expect")
    if [ ! -f "$scratch/screen.txt" ]; then
        fail "$name" "monitor wrote no screen text"
    elif ! grep -q '^Halted at ' "$scratch/run.out"; then
        fail "$name" "did not halt"
    elif ! grep -q " TOS=$want\$" "$scratch/run.out"; then
        fail "$name" "expected TOS=$want, got: $(grep ' TOS=' "$scratch/run.out")"
    elif ! check_screen "$1"; then
        fail "$name" "screen lines not found"
    else
        passed=$((passed + 1))
    fi
}

run_diagnostic() {
    name=$(basename "$1")
    status=0
    rm -f "$scratch/out.c32n"
    "$cc" -I "$include" "$1" -o "$scratch/out.c32n" 2> "$scratch/err" || status=$?
    if [ "$status" -ne 1 ]; then
        fail "$name" "expected exit status 1, got $status"
        return
    fi
    directives error "$1" > "$scratch/want"
    if [ ! -s "$scratch/want" ]; then
        fail "$name" "missing // error: line"
        return
    fi
    while IFS= read -r text; do
        if ! grep -Fq -- "$text" "$scratch/err"; then
            fail "$name" "stderr lacks '$text'"
            return
        fi
    done < "$scratch/want"
    passed=$((passed + 1))
}

for file in "$here"/programs/*.c "$here"/programs/*.HC; do
    [ -f "$file" ] && run_program "$file"
done
for file in "$here"/diagnostics/*.c "$here"/diagnostics/*.HC; do
    [ -f "$file" ] && run_diagnostic "$file"
done

echo "compiler tests: $passed passed, $failed failed"
[ "$failed" -eq 0 ]
