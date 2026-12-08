#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Check the public mode's ordinary and assembly outputs, stack balance and fallback.
set -eu

cc=$1
monitor=$2
native=$3
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

compile() {
    input=$1
    mode=$2
    name=$3
    flag=--no-stack-locals # the frame code of the old path the cache is compared against
    if [ "$mode" = cached ]; then
        flag=--cache-loop-locals
    fi
    "$cc" --compile-all --isa=6 --no-ssa ${flag:+"$flag"} "$input" -o "$scratch/$name.c32n"
    "$cc" --compile-all --isa=6 --no-ssa ${flag:+"$flag"} "$input" -S -o "$scratch/$name.s32"
    "$native" asm "$scratch/$name.s32" > "$scratch/$name.assembled"
    cmp "$scratch/$name.c32n" "$scratch/$name.assembled"
}

fixture=tests/compiler/loop_stack/cache.c
for mode in ordinary cached; do
    compile "$fixture" "$mode" "$mode"
    "$monitor" --native "$scratch/$mode.c32n" --max-clocks 500000         --profile "$scratch/$mode.json" > "$scratch/$mode.run"
    grep -q 'Halted at' "$scratch/$mode.run"
    grep -q 'SP=00EFFFFC RP=01000000 .*TOS=0000002A' "$scratch/$mode.run"
done

# The cache has both shallow read forms, a real exit cleanup and retained frame stores.
# A load at temporary depth two or more remains alongside the preload.
for mode in ordinary cached; do
    awk '/^__S[0-9]+_walk:$/ { keep = 1; next }
         /^[^ ]+:/ && !/^__L[0-9]+:/ { keep = 0 }
         keep { print }' "$scratch/$mode.s32" |
        sed -E 's/^([[:space:]]+[A-Z][A-Z0-9]*)\.(short|long) /\1 /' > "$scratch/$mode.walk"
done
grep -q '^    DUP$' "$scratch/cached.walk"
grep -q '^    OVER$' "$scratch/cached.walk"
awk '/^__L[0-9]+:$/ { label = 1; next }
     /^    DROP$/ && label { found = 1 }
     { label = 0 }
     END { exit !found }' "$scratch/cached.walk"
awk '/^    LIT 1$/ { state = 1; next }
     /^    ADD$/ && state == 1 { state = 2; next }
     /^    DUP$/ && state == 2 { state = 3; next }
     /^    STL -4$/ && state == 3 { found = 1 }
     { state = 0 }
     END { exit !found }' "$scratch/cached.walk"
[ "$(grep -c '^    LDL -4$' "$scratch/cached.walk")" -ge 2 ]
[ "$(grep -c '^    LDL -4$' "$scratch/cached.walk")" -lt "$(grep -c '^    LDL -4$' "$scratch/ordinary.walk")" ]
jq -s -e 'def hits($op): .opcodes[] | select(.mnemonic == $op) | .dispatches;
    (.[0] | hits("STL")) == (.[1] | hits("STL")) and
    (.[0] | hits("LDL")) > (.[1] | hits("LDL"))' "$scratch/ordinary.json" "$scratch/cached.json" > /dev/null

fixture=tests/compiler/loop_stack/cache_fallback.c
compile "$fixture" ordinary fallback-original
compile "$fixture" cached fallback-cached
cmp "$scratch/fallback-original.s32" "$scratch/fallback-cached.s32"
cmp "$scratch/fallback-original.c32n" "$scratch/fallback-cached.c32n"

if "$cc" --compile-all --cache-loop-locals -c "$fixture" -o "$scratch/unexpected.o"         2> "$scratch/error"; then
    echo "Loop cache unexpectedly accepted an ELF object output" >&2
    exit 1
fi
grep -q -- '--cache-loop-locals needs --compile-all native code generation' "$scratch/error"
echo "Private loop cache runtime, emission and exact fallback checks passed."

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
