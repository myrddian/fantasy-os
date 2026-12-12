#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.
#
# CONS32_EMULATOR_GRAPHICS: bench_v1_unchanged, bench_env_refusal and bench_v2_boots (Graphics V2
# Stage 6 Task 6). Usage: emulatorbench-env.sh BENCH KERNEL SOCCER PANEL
set -u
bench=$1 kernel=$2 soccer=$3 panel=$4
out=$(mktemp) || exit 1
trap 'rm -f "$out"' EXIT
fail() { echo "emulatorbench-env: $1" >&2; exit 1; }

CONS32_EMULATOR_GRAPHICS=v3 "$bench" "$kernel" "$soccer" "$panel" >"$out" 2>&1
[ $? -eq 2 ] || fail "v3 did not exit 2"
grep -q 'not "v3"' "$out" || fail "refusal does not echo the value"

env -u CONS32_EMULATOR_GRAPHICS "$bench" "$kernel" "$soccer" "$panel" >"$out" 2>&1 \
	|| fail "unset run failed"
grep -Eq '^Robo-Soccer duel \| None \| [0-9]+ edges \| [0-9.]+ MHz \| [0-9.]+ ms p99$' "$out" \
	|| fail "duel report line changed"
grep -Eq '^1024 x 768 panel \| None \| [0-9]+ edges \| [0-9.]+ MHz \| [0-9.]+ ms p99$' "$out" \
	|| fail "panel report line changed"
grep -q 'V2' "$out" && fail "V1 run mentions V2"

CONS32_EMULATOR_GRAPHICS=v2 "$bench" "$kernel" "$soccer" "$panel" >"$out" 2>&1
[ $? -eq 1 ] || fail "v2 did not exit 1"
grep -q 'duel | V2 machine, 53603200 device bytes' "$out" || fail "duel V2 device bytes"
grep -q 'panel | V2 machine, 53603200 device bytes' "$out" || fail "panel V2 device bytes"
grep -q 'V2 workloads need the LIBGFX V2 driver (Stage 7)' "$out" || fail "missing Stage 7 message"
echo "emulatorbench-env: ok"
