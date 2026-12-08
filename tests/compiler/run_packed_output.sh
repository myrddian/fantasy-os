#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Focused producer checks, without any dependency on a running simulator.
set -eu

cc=$1
native=$2
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

round_trip() {
    source=$1
    shift
    "$cc" --compile-all "$@" "$source" -o "$scratch/flat.c32n"
    "$cc" --compile-all --isa=6 "$@" -S "$source" -o "$scratch/source.s32"
    "$native" asm "$scratch/source.s32" > "$scratch/assembled.c32n"
    cmp "$scratch/flat.c32n" "$scratch/assembled.c32n"
}

round_trip tests/compiler/packed/forms.HC
grep -q '^    LIT.long 1$' "$scratch/source.s32"
grep -q '^    LIT.short 127$' "$scratch/source.s32"
grep -q '^    RDCTX.short 18$' "$scratch/source.s32"
grep -q '^    NOP$' "$scratch/source.s32"
"$cc" tests/compiler/packed/forms.HC -o "$scratch/forms.o"
[ "$(od -An -tx1 -j36 -N4 "$scratch/forms.o" | tr -d '[:space:]')" = 06000000 ]

cat > "$scratch/short_absolute.HC" <<'SOURCE'
I32 main() { asm { JMP.short 0 }; return 42; }
SOURCE
round_trip "$scratch/short_absolute.HC"
if "$cc" "$scratch/short_absolute.HC" -o "$scratch/unexpected.o" 2> "$scratch/error"; then
    echo "The compiler unexpectedly encoded a numeric absolute transfer as ELF short" >&2
    exit 1
fi
grep -q 'operand does not fit the requested native form or target' "$scratch/error"
sed 's/JMP.short/JMP.long/' "$scratch/short_absolute.HC" > "$scratch/long_absolute.HC"
"$cc" "$scratch/long_absolute.HC" -o "$scratch/long_absolute.o"

round_trip tests/compiler/programs/switch_dense_sparse.c
grep -q '^    \.word ' "$scratch/source.s32"
grep -q '^    JMPI$' "$scratch/source.s32"

round_trip tests/benchmarks/mix.c
cp "$scratch/flat.c32n" "$scratch/plain.c32n"
round_trip tests/benchmarks/mix.c --cache-loop-locals
if cmp -s "$scratch/plain.c32n" "$scratch/flat.c32n"; then
    echo "The loop-cache pass produced no packed rewrite" >&2
    exit 1
fi
"$cc" --compile-all --verify-loop-stacks --cache-loop-locals tests/benchmarks/mix.c \
    -o "$scratch/report.c32n" 2> "$scratch/report"
cmp "$scratch/flat.c32n" "$scratch/report.c32n"
grep -q 'loop-stack sort verified .*candidate=j ' "$scratch/report"

# The loop cache turns stack-resident locals and the SSA path off, so the fallback compares with
# a frame build of the old path.
round_trip tests/compiler/loop_stack/cache_fallback.c --no-stack-locals --no-ssa
cp "$scratch/flat.c32n" "$scratch/plain.c32n"
round_trip tests/compiler/loop_stack/cache_fallback.c --cache-loop-locals
cmp "$scratch/plain.c32n" "$scratch/flat.c32n"

if "$cc" --compile-all --isa=5.1 tests/benchmarks/mix.c -o "$scratch/unexpected" \
        2> "$scratch/error"; then
    echo "The compiler unexpectedly accepted a v5.1 target" >&2
    exit 1
fi
grep -q -- '--isa must be 6' "$scratch/error"
echo "Packed C and HolyC32 output, assembly round-trips and loop cache checks passed."

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
