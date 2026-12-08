#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Compiler test harness. Usage: sh tests/compiler/run.sh CC MONITOR NATIVE ELFLINK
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
#   // asm-not: TEXT     optional, repeatable. No line of the -S output may contain TEXT.
#   // ssa-asm, ssa-asm-not, ssa-asm-seq and ssa-asm-seq-not check the selected SSA output.
#   // asm-seq: A | B    optional, repeatable. Consecutive lines of the -S output, leading blanks
#                        removed, must equal A, B, ... exactly, for tests that pin an instruction
#                        sequence (an asm block the peephole pass must leave alone).
#   // asm-seq-not: A | B  optional, repeatable. No consecutive lines may equal A, B, ..., for
#                        tests that pin a rewrite away.
#   // with: PATH        optional, repeatable. As in diagnostics/: a further input file.
#   // cc: OPTIONS       optional, repeatable. Compiler options such as -nostart or --isa=6,
#                        passed before FILE to the compile and to the -S compile. Such a program
#                        is not repeated as an ELF object, whose code is native ISA v2.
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
#
# run_elf.sh repeats every program as an ELF object built with -c and linked by ELFLINK, and
# runs the tests in elf/. run_options.sh checks --isa, -nostart and the __interrupt twin in
# options/. run_load_reuse.sh checks the load_reuse/ shapes with and without --no-load-reuse.
set -u

cc=$1
monitor=$2
native=$3
elflink=$4
case $cc in
/*) ;;
*) cc="$PWD/$cc" ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
include="$root/compiler/runtime/include"
kernel_include="$root/kernel/include"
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

# shellcheck source=tests/compiler/run_programs.sh
. "$here/run_programs.sh"
# shellcheck source=tests/compiler/run_elf.sh
. "$here/run_elf.sh"
# shellcheck source=tests/compiler/run_options.sh
. "$here/run_options.sh"
# shellcheck source=tests/compiler/run_leaf_optimizations.sh
. "$here/run_leaf_optimizations.sh"
# shellcheck source=tests/compiler/run_load_reuse.sh
. "$here/run_load_reuse.sh"
# shellcheck source=tests/compiler/run_ssa.sh
. "$here/run_ssa.sh"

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
    "$cc" --compile-all -I "$include" "$1" $(cat "$scratch/with") -o "$scratch/out.c32n" 2> "$scratch/err" ||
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
            "$cc" --compile-all -I "$include" "$name" $(sed "s|^$here/diagnostics/messages/||" "$scratch/with") \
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
    "$cc" --compile-all --check -I "$include" "$1" $(cat "$scratch/with") 2> "$scratch/err" || status=$?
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

# Without -o, one file writes its stem plus .o in the working directory, and --compile-all writes
# a.c32n.
run_default_output() {
    mkdir "$scratch/default"
    if ! (cd "$scratch/default" && "$cc" -I "$include" "$here/programs/return42.c") 2> "$scratch/err"; then
        fail "default output" "compile failed: $(head -n 1 "$scratch/err")"
    elif [ "$(ls "$scratch/default")" != return42.o ]; then
        fail "default output" "expected only return42.o, got: $(ls "$scratch/default")"
    elif ! head -c 4 "$scratch/default/return42.o" | grep -q ELF; then
        fail "default output" "return42.o is not an ELF object"
    else
        passed=$((passed + 1))
    fi
    mkdir "$scratch/default-all"
    if ! (cd "$scratch/default-all" && "$cc" --compile-all -I "$include" \
        "$here/programs/return42.c") 2> "$scratch/err"; then
        fail "default output all" "compile failed: $(head -n 1 "$scratch/err")"
    elif [ "$(ls "$scratch/default-all")" != a.c32n ]; then
        fail "default output all" "expected only a.c32n, got: $(ls "$scratch/default-all")"
    else
        passed=$((passed + 1))
    fi
    mkdir "$scratch/default-co"
    printf 'int helper(void);\nint main(void) { return helper(); }\n' > "$scratch/default-co/x.c"
    printf 'int helper(void) { return 7; }\n' > "$scratch/default-co/y.c"
    if ! (cd "$scratch/default-co" && "$cc" --compile-all -c -I "$include" x.c y.c) 2> "$scratch/err"; then
        fail "default output compile-all -c" "compile failed: $(head -n 1 "$scratch/err")"
    elif [ "$(ls "$scratch/default-co" | tr '\n' ' ')" != "a.o x.c y.c " ]; then
        fail "default output compile-all -c" "expected a.o, got: $(ls "$scratch/default-co")"
    else
        passed=$((passed + 1))
    fi
}

run_default_output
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
run_elf_tests
run_option_tests
run_leaf_test --frameless-leaves frameless_leaf
run_leaf_test --inline-static-leaves inline_static_leaf
run_load_reuse_tests
run_ssa_tests

echo "compiler tests: $passed passed, $failed failed"
[ "$failed" -eq 0 ]

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
