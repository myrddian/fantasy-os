# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# ELF object tests of the compiler test harness (spec/abi/elf-v1.md), sourced by run.sh, which
# defines fail, directives, with_files and the variables used here, plus elflink, the host test
# linker. The runtime is compiled once with -c. Every program in programs/ is then compiled
# with -c, linked with the runtime object at 00100000 and run, and must give the result of its
# C32N build: the same halt TOS, or the same trap, and the same screen text. Programs with a
# `// cc:` line are skipped, because their options target the C32N image. A program that
# defines no main and has no top-level statements is a library object instead, which elflink
# must refuse to link without a program object. readelf (or greadelf), when present, must
# accept every object.

elf_base=00100000
elf_readelf=$(command -v readelf || command -v greadelf || true)

# Runs IMAGE on the monitor into $scratch/PREFIX.{out,err,txt} and prints its status.
elf_run() {
    status=0
    "$monitor" --native "$1" --max-clocks 50000000 --text "$scratch/$2.txt" \
        > "$scratch/$2.out" 2> "$scratch/$2.err" || status=$?
    printf '%s\n' "$status"
}

# Prints the halt TOS of a run, or the first error line when it did not halt.
elf_result() {
    if grep -q '^Halted at ' "$scratch/$1.out"; then
        sed -n 's/.* TOS=\([0-9A-F]*\).*/\1/p' "$scratch/$1.out"
    else
        printf 'no halt: %s\n' "$(head -n 1 "$scratch/$1.err")"
    fi
}

# Succeeds when readelf is absent or accepts OBJECT with nothing on stderr.
elf_readelf_ok() {
    [ -n "$elf_readelf" ] || return 0
    "$elf_readelf" -h -S -r "$1" > "$scratch/readelf.out" 2> "$scratch/readelf.err" &&
        [ ! -s "$scratch/readelf.err" ]
}

# Compiles FILE and its `// with:` files with -c to $scratch/prog.o.
elf_compile() {
    with_files "$1" > "$scratch/with"
    # shellcheck disable=SC2046
    "$cc" --compile-all -c -I "$include" -I "$kernel_include" "$1" $(cat "$scratch/with") -o "$scratch/prog.o" 2> "$scratch/err"
}

# Links the objects given, or prog.o and rt.o, to $scratch/prog.c32n.
elf_link() {
    [ "$#" -gt 0 ] || set -- "$scratch/prog.o" "$scratch/rt.o"
    "$elflink" -o "$scratch/prog.c32n" -base "$elf_base" "$@" 2> "$scratch/err"
}

# Succeeds when OBJECT defines the entry of a program object. The name can only be in .strtab.
elf_has_entry() {
    LC_ALL=C grep -aq '__cc_entry' "$1"
}

# A library object built from a program: its C32N build halts with 0, and elflink must refuse
# it with the runtime, since neither is a program object.
elf_check_library() {
    elf_run "$scratch/flat.c32n" flat > /dev/null
    if [ "$(elf_result flat)" != 00000000 ]; then
        fail "$name" "no __cc_entry, but the C32N build gives '$(elf_result flat)', not 0"
    elif elf_link; then
        fail "$name" "elflink linked library objects only"
    elif ! grep -q "no program object" "$scratch/err"; then
        fail "$name" "elflink did not report the missing program object: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
}

run_elf_program() {
    name="elf $(basename "$1")"
    [ -z "$(directives cc "$1")" ] || return 0
    rm -f "$scratch/prog.o" "$scratch/prog.c32n" "$scratch/flat.txt" "$scratch/elf.txt"
    # shellcheck disable=SC2046
    if ! "$cc" --compile-all -I "$include" -I "$kernel_include" "$1" $(with_files "$1") -o "$scratch/flat.c32n" 2> "$scratch/err"; then
        fail "$name" "C32N build failed: $(head -n 1 "$scratch/err")"
    elif ! elf_compile "$1"; then
        fail "$name" "-c failed: $(head -n 1 "$scratch/err")"
    elif ! elf_readelf_ok "$scratch/prog.o"; then
        fail "$name" "readelf rejects the object: $(head -n 1 "$scratch/readelf.err")"
    elif ! elf_has_entry "$scratch/prog.o"; then
        elf_check_library
    elif ! elf_link; then
        fail "$name" "elflink failed: $(head -n 1 "$scratch/err")"
    else
        flat_status=$(elf_run "$scratch/flat.c32n" flat)
        elf_status=$(elf_run "$scratch/prog.c32n" elf)
        flat=$(elf_result flat)
        got=$(elf_result elf)
        if [ "$flat_status" -ne 0 ] && [ "$elf_status" -eq 0 ]; then
            fail "$name" "the C32N build stopped with status $flat_status, the ELF build with 0"
        elif [ "$got" != "$flat" ]; then
            fail "$name" "expected '$flat' as from the C32N build, got '$got'"
        elif ! cmp -s "$scratch/flat.txt" "$scratch/elf.txt"; then
            fail "$name" "the screen differs from the C32N build"
        else
            passed=$((passed + 1))
        fi
    fi
}

# Prints the word of .data at byte OFFSET (hex) in OBJECT, from readelf -x, whose lines are an
# address and four words.
elf_data_word() {
    want=$((0x$2))
    "$elf_readelf" -x .data "$1" | while read -r addr w0 w1 w2 w3 rest; do
        case $addr in 0x*) ;; *) continue ;; esac
        index=$(((want - addr) / 4))
        [ "$want" -ge "$((addr))" ] && [ "$index" -lt 4 ] || continue
        eval "printf '%s\n' \"\$w$index\""
    done
}

# &array[3] in a static initializer: one R_CONS32_32 in .rel.data naming array, and 12 in place
# in the .data word at its r_offset.
run_elf_addend() {
    name="elf addend"
    file="$here/elf/addend.c"
    expect=$(printf '%08X' "$(directives expect "$file")")
    if ! elf_compile "$file" || ! elf_link; then
        fail "$name" "build failed: $(head -n 1 "$scratch/err")"
        return
    fi
    elf_run "$scratch/prog.c32n" elf > /dev/null
    if [ "$(elf_result elf)" != "$expect" ]; then
        fail "$name" "expected TOS=$expect, got '$(elf_result elf)'"
        return
    fi
    if [ -z "$elf_readelf" ]; then
        echo "note: readelf not found, skipping the addend byte check" >&2
        passed=$((passed + 1))
        return
    fi
    offset=$("$elf_readelf" -r "$scratch/prog.o" |
        awk "/'.rel.data'/ { in_data = 1; next } /^Relocation/ { in_data = 0 }
             in_data && \$NF == \"array\" { print \$1; exit }")
    if [ -z "$offset" ]; then
        fail "$name" "no .rel.data relocation names array"
    elif [ "$(elf_data_word "$scratch/prog.o" "$offset")" != 0c000000 ]; then
        fail "$name" "the .data word at $offset is '$(elf_data_word "$scratch/prog.o" "$offset")', not 0c000000"
    else
        passed=$((passed + 1))
    fi
}

# Program and library objects: the runtime is a library object, main links in either order,
# and elflink needs exactly one program object.
run_elf_entries() {
    if elf_has_entry "$scratch/rt.o"; then
        fail "elf runtime entry" "the runtime object defines __cc_entry"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" -c -I "$include" "$here/elf/return3.c" -o "$scratch/m.o" 2> "$scratch/err" ||
        ! "$cc" -c -I "$include" "$here/elf/addend.c" -o "$scratch/p2.o" 2> "$scratch/err"; then
        fail "elf entries" "-c failed: $(head -n 1 "$scratch/err")"
        return
    fi
    for order in "m.o rt.o" "rt.o m.o"; do
        set -- $order
        if ! elf_link "$scratch/$1" "$scratch/$2"; then
            fail "elf $order" "elflink failed: $(head -n 1 "$scratch/err")"
            continue
        fi
        elf_run "$scratch/prog.c32n" elf > /dev/null
        if [ "$(elf_result elf)" != 00000003 ]; then
            fail "elf $order" "expected TOS=00000003, got '$(elf_result elf)'"
        else
            passed=$((passed + 1))
        fi
    done
    if elf_link "$scratch/m.o" "$scratch/p2.o" "$scratch/rt.o"; then
        fail "elf two programs" "elflink linked two program objects"
    elif ! grep "more than one program object" "$scratch/err" | grep "m.o" | grep -q "p2.o"; then
        fail "elf two programs" "elflink did not name both objects: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
    if elf_link "$scratch/rt.o"; then
        fail "elf library only" "elflink linked library objects only"
    elif ! grep "no program object" "$scratch/err" | grep -q "rt.o"; then
        fail "elf library only" "elflink did not name the objects: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
}

# Option combinations that -c rejects, and a link with an undefined symbol.
run_elf_errors() {
    for opt in -S -E; do
        if "$cc" --compile-all -c "$opt" -I "$include" "$here/programs/return42.c" -o "$scratch/x" \
            2> "$scratch/err"; then
            fail "elf -c $opt" "accepted"
        elif ! grep -q -- "-c" "$scratch/err"; then
            fail "elf -c $opt" "no diagnostic naming -c"
        else
            passed=$((passed + 1))
        fi
    done
    if ! elf_compile "$here/elf/unresolved.c"; then
        fail "elf unresolved" "-c failed: $(head -n 1 "$scratch/err")"
    elif elf_link; then
        fail "elf unresolved" "elflink accepted an undefined symbol"
    elif ! grep -q "elf_missing_function" "$scratch/err"; then
        fail "elf unresolved" "elflink did not name the symbol: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
}

# Compiling the forced call alone cannot inspect the external object. Compiling both inputs
# together reveals the recursion. Each case must fail at the direct call with its own reason.
run_elf_inline_cycle() {
    for visibility in external visible; do
        set -- "$here/elf/inline_external.c"
        why="a reachable callee has no visible definition"
        if [ "$visibility" = visible ]; then
            set -- "$@" "$here/elf/inline_callback.c"
            why="recursive call cycle"
        fi
        if "$cc" --compile-all -c "$@" -o "$scratch/inline-cycle.o" 2> "$scratch/err"; then
            fail "elf inline $visibility cycle" "accepted forced inline"
        elif ! grep -Fq "cannot __always_inline 'recursive_step': $why" "$scratch/err"; then
            fail "elf inline $visibility cycle" "$(cat "$scratch/err")"
        else
            passed=$((passed + 1))
        fi
    done
}

run_elf_tests() {
    rt="$root/compiler/runtime"
    if ! "$cc" --compile-all -c -I "$include" "$rt/string.c" "$rt/malloc.c" "$rt/print.c" "$rt/console.c" \
        -o "$scratch/rt.o" 2> "$scratch/err"; then
        fail "elf runtime" "-c failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if ! elf_readelf_ok "$scratch/rt.o"; then
        fail "elf runtime" "readelf rejects the object: $(head -n 1 "$scratch/readelf.err")"
    fi
    [ -n "$elf_readelf" ] || echo "note: readelf not found, skipping the readelf checks" >&2
    for file in "$here"/programs/*.c "$here"/programs/*.HC; do
        [ -f "$file" ] && run_elf_program "$file"
    done
    run_elf_addend
    run_elf_inline_cycle
    run_elf_entries
    run_elf_errors
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
