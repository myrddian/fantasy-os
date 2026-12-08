#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# ld tests. Usage: sh tests/ld/run.sh LD CC ELFLINK MONITOR SYMBOLS LIBC
#
# LD is build/cons32-ld, CC build/cons32cc, ELFLINK the host test linker, MONITOR the monitor and
# SYMBOLS build/ld-symbols, which prints an object's symbol table (tests/ld/symbols.c), and LIBC
# build/libc.o, the C library.
#
# programs.sh links multi-object programs, each file compiled on its own, into one object with
# LD, links that object with the runtime through ELFLINK and runs the image. It must give what
# the --compile-all build of the same files gives. checks.sh covers the symbol table of the
# output, deterministic output and every failure, which must exit 1 and write nothing.
# malformed.sh patches bytes of real objects and checks that ld refuses each one. libc.sh covers
# the C library and the library options. The other scripts link with --nostdlib.
set -u

ld=$1
cc=$2
elflink=$3
monitor=$4
symbols=$5
libc=$6

absolute() {
    case $1 in
    /*) printf '%s\n' "$1" ;;
    *) printf '%s\n' "$PWD/$1" ;;
    esac
}
ld=$(absolute "$ld")
symbols=$(absolute "$symbols")
libc=$(absolute "$libc")
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
include="$root/compiler/runtime/include"
kernel_include="$root/kernel/include"
fixtures="$here/fixtures"
elf_readelf=$(command -v readelf || command -v greadelf || true)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

passed=0
failed=0

fail() {
    echo "FAIL ld $1: $2" >&2
    failed=$((failed + 1))
}

pass() {
    passed=$((passed + 1))
}

# Prints the values of FILE's `// NAME:` lines.
directives() {
    sed -n "s|^// $1: ||p" "$2" | tr -d '\r'
}

# Compiles one file on its own: compile SOURCE OBJECT.
compile() {
    "$cc" -I "$include" -I "$kernel_include" "$1" -o "$2" 2> "$scratch/err"
}

# Runs IMAGE on the monitor into $scratch/PREFIX.{out,err,txt}.
run_image() {
    "$monitor" --native "$1" --max-clocks 50000000 --text "$scratch/$2.txt" \
        > "$scratch/$2.out" 2> "$scratch/$2.err" || true
}

# Prints the halt TOS of a run, or the first error line when it did not halt.
result() {
    if grep -q '^Halted at ' "$scratch/$1.out"; then
        sed -n 's/.* TOS=\([0-9A-F]*\).*/\1/p' "$scratch/$1.out"
    else
        printf 'no halt: %s\n' "$(head -n 1 "$scratch/$1.err")"
    fi
}

# Succeeds when OBJECT defines the global __cc_entry, by its symbol table.
has_entry() {
    "$symbols" "$1" 2> /dev/null | awk '$2 == "G" && $3 != "UND" && $5 == "__cc_entry" { found = 1 }
                                       END { exit !found }'
}

if ! "$cc" --compile-all -c -I "$include" "$root/compiler/runtime/string.c" \
    "$root/compiler/runtime/malloc.c" "$root/compiler/runtime/print.c" \
    "$root/compiler/runtime/console.c" -o "$scratch/rt.o" 2> "$scratch/err"; then
    echo "FAIL ld: the runtime object did not build: $(head -n 1 "$scratch/err")" >&2
    exit 1
fi
for name in main count table pair dup heap long; do
    if ! compile "$fixtures/$name.c" "$scratch/$name.o"; then
        echo "FAIL ld: fixture $name.c did not compile: $(head -n 1 "$scratch/err")" >&2
        exit 1
    fi
done

# shellcheck source=tests/ld/programs.sh
. "$here/programs.sh"
# shellcheck source=tests/ld/checks.sh
. "$here/checks.sh"
# shellcheck source=tests/ld/malformed.sh
. "$here/malformed.sh"
# shellcheck source=tests/ld/libc.sh
. "$here/libc.sh"
# shellcheck source=tests/ld/align.sh
. "$here/align.sh"

run_program_tests
run_symbol_tests
run_determinism_tests
run_failure_tests
run_malformed_tests
run_libc_tests
run_align_tests

echo "ld tests: $passed passed, $failed failed"
[ "$failed" -eq 0 ]

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
