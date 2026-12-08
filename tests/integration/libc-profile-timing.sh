#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Compare the scalar and profiled memory routines in otherwise equivalent standalone guests.
set -eu

cc=$1
monitor=$2
runtime=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

# runtime is the profiled libc as built; forced takes the block path at every length, so its
# edges against the scalar ones give the crossover points that COPY_MIN, OVERLAP_MIN and FILL_MIN
# in profile/memory.c are set from.
for variant in runtime forced; do
    mkdir "$scratch/$variant"
    for name in start.c malloc.c print.c console.c include; do
        ln -s "$PWD/$runtime/$name" "$scratch/$variant/$name"
    done
done
{
    printf '#define CONS32_BLOCK_LIBC\n'
    cat "$runtime/string.c" "$runtime/profile/memory.c"
} > "$scratch/runtime/string.c"
sed -e 's/^#define COPY_MIN .*/#define COPY_MIN 0u/' -e 's/^#define OVERLAP_MIN .*/#define OVERLAP_MIN 0u/' \
    -e 's/^#define FILL_MIN .*/#define FILL_MIN 0u/' "$scratch/runtime/string.c" > "$scratch/forced/string.c"

program() {
    case $1 in
        memcpy) operation='memcpy(out, in, n)'; result='out[0] == 0xaabbccddu' ;;
        memmove) operation='memmove(in + 1, in, n)'; result='in[1] == 0xaabbccddu' ;;
        memset) operation='memset(out, 0x6d, n)'; result='out[0] == 0x6d6d6d6du' ;;
    esac
    cat > "$scratch/probe.c" <<SOURCE
#include <stdint.h>
#include <string.h>
static unsigned in[256] = {0xaabbccddu};
static unsigned out[256];
int main(void)
{
    size_t n = $2;
    uint32_t start = __builtin_rdctx(15);
    $operation;
    uint32_t elapsed = __builtin_rdctx(15) - start;
    return $result ? (int)elapsed : 0;
}
SOURCE
}

edges() {
    CONS32_RUNTIME=$1 "$cc" --compile-all --isa=6 -o "$scratch/probe.c32n" "$scratch/probe.c"
    "$monitor" --native "$scratch/probe.c32n" --max-clocks 2000000 > "$scratch/trace"
    grep -F 'Halted at' "$scratch/trace" >/dev/null
    elapsed=$(sed -n 's/.*TOS=\([0-9A-F]*\)$/\1/p' "$scratch/trace")
    test -n "$elapsed" && test "$elapsed" != 00000000
    printf '%d\n' "0x$elapsed"
}

printf 'operation bytes scalar-edges profiled-edges block-edges\n'
for name in memcpy memmove memset; do
    crossover=
    for bytes in 4 8 12 15 16 17 20 24 28 32 36 40 44 48 52 56 60 64 96 128 256 259 512; do
        program "$name" "$bytes"
        scalar=$(edges "$runtime")
        profiled=$(edges "$scratch/runtime")
        block=$(edges "$scratch/forced")
        printf '%s %s %s %s %s\n' "$name" "$bytes" "$scalar" "$profiled" "$block"
        if [ "$block" -lt "$scalar" ]; then
            crossover=${crossover:-$bytes}
        else
            crossover=
        fi
        if [ "$bytes" -eq 256 ]; then
            scalar_start=$scalar
            profiled_start=$profiled
        fi
    done
    scalar_delta=$((scalar - scalar_start))
    profiled_delta=$((profiled - profiled_start))
    test "$profiled_delta" -lt "$scalar_delta"
    printf '%s marginal over 64 words: %s -> %s edges\n' "$name" "$scalar_delta" "$profiled_delta"
    printf '%s crossover: the block path is cheaper from %s bytes\n' "$name" "${crossover:-none}"
done

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
