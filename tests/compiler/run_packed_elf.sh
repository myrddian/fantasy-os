#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Verify packed relocations at both slot offsets and execute linked and flat output.
set -eu

cc=$1
ld=$2
elflink=$3
monitor=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

read_word() {
    # The ELF fields are little-endian on all hosts.
    set -- $(od -An -tu1 -j "$2" -N4 "$1")
    [ "$#" -eq 4 ]
    printf '%d\n' "$(($1 + 256 * $2 + 65536 * $3 + 16777216 * $4))"
}

write_word() {
    number=$3
    {
        for byte in 1 2 3 4; do
            octal=$(printf '%03o' "$((number % 256))")
            printf '%b' "\\0$octal"
            number=$((number / 256))
        done
    } | dd of="$1" bs=1 seek="$2" conv=notrunc 2> /dev/null
}

run_image() {
    "$monitor" --native "$1" --max-clocks 500000 > "$scratch/run"
    grep -q '^Halted at ' "$scratch/run"
    grep -q "SP=00EFFFFC RP=01000000 .*TOS=$2" "$scratch/run"
}

# Shell word splitting is intentional for this exact list of repository C sources.
runtime=$(printf '%s\n' compiler/runtime/*.c | awk '!/(libc_)?start[.]c$/')
"$cc" --compile-all -c -I compiler/runtime/include $runtime -o "$scratch/runtime.o"

fixture=tests/compiler/packed/elf_odd.HC
"$cc" "$fixture" -o "$scratch/probe.o"
"$cc" --compile-all "$fixture" -o "$scratch/flat.c32n"
run_image "$scratch/flat.c32n" 0000002A

table=$(read_word "$scratch/probe.o" 32)
text=$(read_word "$scratch/probe.o" "$((table + 40 + 16))")
text_size=$(read_word "$scratch/probe.o" "$((table + 40 + 20))")
rel_text=$(read_word "$scratch/probe.o" "$((table + 7 * 40 + 16))")
rel_data=$(read_word "$scratch/probe.o" "$((table + 8 * 40 + 16))")
first=$(read_word "$scratch/probe.o" "$rel_text")
second=$(read_word "$scratch/probe.o" "$((rel_text + 8))")
[ "$((text_size % 4))" -eq 2 ]
[ "$(read_word "$scratch/probe.o" "$((table + 40 + 32))")" -eq 2 ]
[ "$((first % 4))" -eq 2 ] && [ "$((second % 4))" -eq 0 ]
[ "$(($(read_word "$scratch/probe.o" "$((rel_text + 4))") % 256))" -eq 2 ]
[ "$(($(read_word "$scratch/probe.o" "$((rel_data + 4))") % 256))" -eq 1 ]

"$ld" --nostdlib --export memset --export cons32_heap_init --export cons32_console_init \
    -o "$scratch/merged.o" "$scratch/probe.o" "$scratch/runtime.o"
"$elflink" -base 00100000 -o "$scratch/merged.c32n" "$scratch/merged.o"
"$elflink" -base 00100000 -o "$scratch/linked.c32n" "$scratch/probe.o" "$scratch/runtime.o"
cmp "$scratch/linked.c32n" "$scratch/merged.c32n"
run_image "$scratch/linked.c32n" 0000002A
runtime_table=$(read_word "$scratch/runtime.o" 32)
runtime_text_size=$(read_word "$scratch/runtime.o" "$((runtime_table + 40 + 20))")
# The probe's text ends on a halfword, so the runtime's starts a word on, after a NOP (43 00),
# as ld lays merged objects out (spec/abi/elf-v1.md#merged-objects). The combined text ends on a
# halfword, and is padded to a word with FFFF, only when the runtime's text size, which changes
# with the runtime's sources, leaves it so.
[ "$(od -An -tx1 -j "$((8 + 0x100000 + text_size))" -N2 "$scratch/linked.c32n" | tr -d '[:space:]')" = 4300 ]
gap=$((8 + 0x100000 + text_size + 2 + runtime_text_size))
if [ "$((runtime_text_size % 4))" -eq 2 ]; then
    [ "$(od -An -tx1 -j "$gap" -N2 "$scratch/linked.c32n" | tr -d '[:space:]')" = ffff ]
fi

reject_mutation() {
    cp "$scratch/probe.o" "$scratch/bad.o"
    write_word "$scratch/bad.o" "$1" "$2"
    if "$ld" --nostdlib -o "$scratch/bad-merged.o" "$scratch/bad.o" "$scratch/runtime.o" \
            > "$scratch/err" 2>&1 ||
       "$elflink" -base 00100000 -o "$scratch/bad.c32n" "$scratch/bad.o" "$scratch/runtime.o" \
            > "$scratch/err" 2>&1; then
        echo "A packed object reader accepted $3" >&2
        exit 1
    fi
    [ ! -f "$scratch/bad-merged.o" ] && [ ! -f "$scratch/bad.c32n" ]
}

info=$(read_word "$scratch/probe.o" "$((rel_text + 4))")
reject_mutation 36 0 'an earlier object version'
reject_mutation "$rel_text" 0 'an opcode relocation'
reject_mutation "$((rel_text + 4))" "$((info - 1))" 'a data relocation in text'
reject_mutation "$((rel_text + 8))" "$first" 'a duplicate relocation'
reject_mutation "$rel_text" "$((text_size - 2))" 'a truncated relocation'
reject_mutation "$((table + 2 * 40 + 16))" "$text" 'overlapping sections'
reject_mutation "$((text + first))" 1 'an odd statically resolved call'

"$cc" --compile-all -c tests/compiler/programs/switch_dense_sparse.c -o "$scratch/switch.o"
"$cc" --compile-all tests/compiler/programs/switch_dense_sparse.c -o "$scratch/switch-flat.c32n"
"$elflink" -base 00100000 -o "$scratch/switch-linked.c32n" "$scratch/switch.o" "$scratch/runtime.o"
run_image "$scratch/switch-flat.c32n" F5A22A60
run_image "$scratch/switch-linked.c32n" F5A22A60
echo "Packed ELF widths, relocation validation, alignment gap and linked execution checks passed."

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
