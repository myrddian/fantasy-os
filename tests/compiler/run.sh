#!/bin/sh
# Compiler test harness. Usage: sh tests/compiler/run.sh CC MONITOR NATIVE
#
# programs/*.c and programs/*.HC are compiled, run on the monitor and checked. Comment lines
# (the comment must start at column 0 of its line):
#   // expect: 0xVALUE   required unless trap is given. The halt TOS, as hex of up to 8 digits.
#   // trap: N           instead of expect: the run must not halt but stop with the CPU fault
#                        `Micro_Trap reason N` (decimal), and the monitor must exit nonzero.
#   // screen: TEXT      optional, repeatable. After the run, each TEXT must be a whole line of
#                        the text screen, in this order, others may sit between them.
#   // stacks: any      optional. Skip the balanced-stack check, for programs that halt inside a
#                        call (abort, exit).
#   // asm: TEXT         optional, repeatable. Some line of the -S output must contain TEXT, for
#                        tests that pin a lowering (a jump table's JMPI, for example).
#   // asm-seq: A | B    optional, repeatable. Consecutive lines of the -S output, leading blanks
#                        removed, must equal A, B, ... exactly, for tests that pin an instruction
#                        sequence (an asm block the peephole pass must leave alone).
#   // with: PATH        optional, repeatable. As in diagnostics/: a further input file.
# The run is `MONITOR --native out.c32n --max-clocks 50000000 --text screen.txt` and must halt
# with that one word on the data stack and the return stack empty.
# Every program is also compiled with -S, and `NATIVE asm` of that text must reproduce the image
# byte for byte.
#
# diagnostics/*.c and diagnostics/*.HC must fail to compile with exit status 1. Each
#   // error: SUBSTRING
# line names text that stderr must contain. The compiler is invoked as
#   CC -I compiler/runtime/include FILE -o out.c32n
# so later tasks find the runtime headers; sources of the runtime are located by the compiler.
#
# diagnostics/messages/*.c pin positions: the compiler runs from inside messages/ as
#   CC -I compiler/runtime/include NAME -o out
# and stderr must equal the `// error:` lines exactly, in order, with nothing else. These lines
# give the whole message, so file:line:col of each error is checked. A `// runtime: copy` line
# makes the compiler find a copy of compiler/runtime outside any directory named runtime, through
# CONS32_RUNTIME. A `// not: SUBSTRING` line names text stderr must not contain.
#
# sema/*.c and sema/*.HC must pass `CC --check -I compiler/runtime/include FILE` (parse and check
# only) with exit status 0 and nothing on stderr.
#
# In diagnostics/ and sema/, each `// with: PATH` line adds PATH (relative to the test's
# directory, for example units/b.c) as a further input after FILE, so a test can be a program
# of several files. Files in subdirectories are not run on their own.
#
# preproc/*.c and preproc/*.HC run from inside preproc/ as `CC -E -I system NAME -o out`, so
# __FILE__ and diagnostics show relative paths. With a NAME.expected beside the test, the compile
# must succeed and its output must equal that file. Without one, the test uses `// error:` lines
# as diagnostics/ does.
set -u

cc=$1
monitor=$2
native=$3
case $cc in
/*) ;;
*) cc="$PWD/$cc" ;;
esac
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

# Compiles FILE with -S, assembles the text and compares it with out.c32n.
check_assembly() {
    # shellcheck disable=SC2046
    if ! "$cc" -S -I "$include" "$1" $(cat "$scratch/with") -o "$scratch/out.s32" \
        2> "$scratch/err"; then
        fail "$name" "-S failed: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! "$native" asm "$scratch/out.s32" > "$scratch/re.c32n" 2> "$scratch/err"; then
        fail "$name" "-S output does not assemble: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! cmp -s "$scratch/out.c32n" "$scratch/re.c32n"; then
        fail "$name" "-S output assembles to a different image"
        return 1
    fi
    directives asm "$1" > "$scratch/want"
    while IFS= read -r text; do
        if ! grep -Fq -- "$text" "$scratch/out.s32"; then
            fail "$name" "-S output lacks '$text'"
            return 1
        fi
    done < "$scratch/want"
    check_sequences "$1"
}

# Every `// asm-seq:` of FILE must appear as consecutive lines of out.s32.
check_sequences() {
    directives asm-seq "$1" > "$scratch/want"
    while IFS= read -r seq; do
        if ! awk -v seq="$seq" 'BEGIN { n = split(seq, want, / *\| */) }
             { sub(/^[ \t]+/, ""); line[NR] = $0 }
             END {
                 for (i = 1; i + n - 1 <= NR; i++) {
                     for (k = 1; k <= n && line[i + k - 1] == want[k]; k++) { }
                     if (k > n) exit 0
                 }
                 exit 1
             }' "$scratch/out.s32"; then
            fail "$name" "-S output lacks the sequence '$seq'"
            return 1
        fi
    done < "$scratch/want"
}

# Checks the result of a run that must stop with trap reason $2 (run status in $3).
check_trap() {
    if [ "$3" -eq 0 ]; then
        fail "$name" "monitor exited 0, expected trap $2"
    elif grep -q '^Halted at ' "$scratch/run.out"; then
        fail "$name" "halted, expected trap $2"
    elif ! grep -q '^Faulted at ' "$scratch/run.out" ||
        ! grep -qx "CPU fault: Micro_Trap reason $2" "$scratch/run.err"; then
        fail "$name" "expected Micro_Trap reason $2, got: $(head -n 1 "$scratch/run.err")"
    else
        passed=$((passed + 1))
    fi
}

# Prints the program's expected trap reason, or nothing, and fails a malformed one.
trap_reason() {
    reason=$(directives trap "$1" | head -n 1)
    case $reason in
    '') ;;
    [0-9] | [0-9][0-9]) printf '%s\n' "$reason" ;;
    *) return 1 ;;
    esac
}

run_program() {
    name=$(basename "$1")
    if ! reason=$(trap_reason "$1"); then
        fail "$name" "malformed // trap: (want a decimal reason)"
        return
    fi
    expect=$(directives expect "$1" | head -n 1)
    if [ -n "$reason" ] && [ -n "$expect" ]; then
        fail "$name" "// trap: and // expect: are exclusive"
        return
    fi
    [ -n "$reason" ] && expect=0x0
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
    with_files "$1" > "$scratch/with"
    # shellcheck disable=SC2046
    if ! "$cc" -I "$include" "$1" $(cat "$scratch/with") -o "$scratch/out.c32n" 2> "$scratch/err"; then
        fail "$name" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if [ ! -f "$scratch/out.c32n" ]; then
        fail "$name" "compiler exited 0 but wrote no output"
        return
    fi
    if ! check_assembly "$1"; then
        return
    fi
    status=0
    "$monitor" --native "$scratch/out.c32n" --max-clocks 50000000 \
        --text "$scratch/screen.txt" > "$scratch/run.out" 2> "$scratch/run.err" || status=$?
    if [ -n "$reason" ]; then
        check_trap "$1" "$reason" "$status"
        return
    fi
    if [ "$status" -ne 0 ]; then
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
    elif ! directives stacks "$1" | grep -q '^any$' &&
        ! grep -q " SP=00EFFFFC RP=01000000 " "$scratch/run.out"; then
        fail "$name" "stacks not balanced: $(grep ' TOS=' "$scratch/run.out")"
    elif ! check_screen "$1"; then
        fail "$name" "screen lines not found"
    else
        passed=$((passed + 1))
    fi
}

# Checks that a compile of FILE (named NAME) exited with STATUS 1 and printed every `// error:` text.
check_errors() {
    if [ "$3" -ne 1 ]; then
        fail "$2" "expected exit status 1, got $3"
        return
    fi
    directives error "$1" > "$scratch/want"
    if [ ! -s "$scratch/want" ]; then
        fail "$2" "missing // error: line"
        return
    fi
    while IFS= read -r text; do
        if ! grep -Fq -- "$text" "$scratch/err"; then
            fail "$2" "stderr lacks '$text'"
            return
        fi
    done < "$scratch/want"
    passed=$((passed + 1))
}

# Prints the extra inputs named by `// with:` lines of FILE, one per line, as absolute paths.
with_files() {
    directives with "$1" | while IFS= read -r extra; do
        printf '%s\n' "$(dirname "$1")/$extra"
    done
}

run_diagnostic() {
    status=0
    rm -f "$scratch/out.c32n"
    with_files "$1" > "$scratch/with"
    # shellcheck disable=SC2046
    "$cc" -I "$include" "$1" $(cat "$scratch/with") -o "$scratch/out.c32n" 2> "$scratch/err" ||
        status=$?
    check_errors "$1" "$(basename "$1")" "$status"
}

# Succeeds when stderr contains text that FILE names with a `// not:` line.
has_forbidden_text() {
    directives not "$1" > "$scratch/forbidden"
    while IFS= read -r text; do
        if grep -Fq -- "$text" "$scratch/err"; then
            return 0
        fi
    done < "$scratch/forbidden"
    return 1
}

# Checks stderr of messages/ test NAME: exactly its `// error:` lines, no `// not:` text.
run_message() {
    name=$(basename "$1")
    status=0
    rm -f "$scratch/out.c32n"
    if directives runtime "$1" | grep -q '^copy$'; then
        rm -rf "$scratch/rtcopy"
        cp -R "$root/compiler/runtime" "$scratch/rtcopy"
        runtime_dir="$scratch/rtcopy"
    else
        runtime_dir=
    fi
    with_files "$1" > "$scratch/with"
    # shellcheck disable=SC2046
    (cd "$here/diagnostics/messages" &&
        CONS32_RUNTIME=${runtime_dir:-${CONS32_RUNTIME:-}} \
            "$cc" -I "$include" "$name" $(sed "s|^$here/diagnostics/messages/||" "$scratch/with") \
            -o "$scratch/out.c32n") 2> "$scratch/err" || status=$?
    directives error "$1" > "$scratch/want"
    if [ "$status" -ne 1 ]; then
        fail "$name" "expected exit status 1, got $status"
    elif [ ! -s "$scratch/want" ]; then
        fail "$name" "missing // error: line"
    elif ! diff -u "$scratch/want" "$scratch/err" > "$scratch/diff"; then
        fail "$name" "stderr differs from the // error: lines"
        cat "$scratch/diff" >&2
    elif has_forbidden_text "$1"; then
        fail "$name" "stderr has text named by // not:"
    else
        passed=$((passed + 1))
    fi
}

run_sema() {
    name=$(basename "$1")
    status=0
    with_files "$1" > "$scratch/with"
    # shellcheck disable=SC2046
    "$cc" --check -I "$include" "$1" $(cat "$scratch/with") 2> "$scratch/err" || status=$?
    if [ "$status" -ne 0 ]; then
        fail "$name" "check failed: $(head -n 1 "$scratch/err")"
    elif [ -s "$scratch/err" ]; then
        fail "$name" "unexpected stderr: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
}

run_preproc() {
    name=$(basename "$1")
    expected="${1%.*}.expected"
    status=0
    rm -f "$scratch/pp.out"
    (cd "$here/preproc" && "$cc" -E -I system "$name" -o "$scratch/pp.out") 2> "$scratch/err" ||
        status=$?
    if [ ! -f "$expected" ]; then
        check_errors "$1" "$name" "$status"
    elif [ "$status" -ne 0 ]; then
        fail "$name" "preprocessing failed: $(head -n 1 "$scratch/err")"
    elif [ ! -f "$scratch/pp.out" ]; then
        fail "$name" "compiler exited 0 but wrote no output"
    elif ! diff -u "$expected" "$scratch/pp.out" > "$scratch/diff"; then
        fail "$name" "output differs from $(basename "$expected")"
        cat "$scratch/diff" >&2
    else
        passed=$((passed + 1))
    fi
}

for file in "$here"/programs/*.c "$here"/programs/*.HC; do
    [ -f "$file" ] && run_program "$file"
done
for file in "$here"/diagnostics/*.c "$here"/diagnostics/*.HC; do
    [ -f "$file" ] && run_diagnostic "$file"
done
for file in "$here"/diagnostics/messages/*.c; do
    [ -f "$file" ] && run_message "$file"
done
for file in "$here"/sema/*.c "$here"/sema/*.HC; do
    [ -f "$file" ] && run_sema "$file"
done
for file in "$here"/preproc/*.c "$here"/preproc/*.HC; do
    [ -f "$file" ] && run_preproc "$file"
done

echo "compiler tests: $passed passed, $failed failed"
[ "$failed" -eq 0 ]
