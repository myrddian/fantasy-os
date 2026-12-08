#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run from the repository root with the normal LIBGFX and kernel build available.
set -eu

mcp=build/cons32-mcp
kernel=build/kernel.c32n
system_img=build/system.img
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"queue-bench","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=50000000
STEP_CLOCKS=50000000
. tests/integration/kernel/session.sh

cat > "$scratch/queue_trial.c" <<'C'
#define GFX_SEQ_QUEUE_TRIAL 1
#include "queue_seq.c"
C
build/cons32cc --isa=6 -I kernel/include -I system/libgfx \
    -o "$scratch/queue_seq.o" "$scratch/queue_trial.c"
# Use the packaged object's order and export list for the private comparison library.
make --no-print-directory -f Makefile -f - SEQ_GFX_BENCH="$scratch" "$scratch/libgfx-trial.o" >&2 <<'MAKE'
trial_objects = $(patsubst build/libgfx-objs/queue_seq.o,$(SEQ_GFX_BENCH)/queue_seq.o,$(LIBGFX_OBJECTS))
$(SEQ_GFX_BENCH)/libgfx-trial.o: $(trial_objects) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBGFX_NAMES)) -o $@ $(trial_objects)
MAKE

sh tests/integration/kernel/gfx_seq.sh "$mcp" "$kernel" build/cons32cc build/cons32-ld \
    build/cons32-disk "$system_img" build/libc.o "$scratch/libgfx-trial.o" trial >&2
build/cons32cc --isa=6 -I kernel/include -o "$scratch/queue-bench.o" \
    tests/benchmarks/sequencer-gfx.c

run_queue() {
    mode=$1
    libgfx=$2
    build/cons32-ld --libc build/libc.o -o "$scratch/QBENCH" "$scratch/queue-bench.o" "$libgfx"
    cp "$system_img" "$scratch/gfx.img"
    build/cons32-disk "$scratch/gfx.img" put "$scratch/QBENCH" /BIN/QBENCH
    start "$mode"
    keys "run qbench $mode\n"
    clocks "$STEP_CLOCKS"
    clocks "$STEP_CLOCKS"
    screen
    finish "$scratch/gfx.img"
    expect 1 "/> run qbench $mode" 'any(.[]; . == "exit 84")'
    jq -r -s 'map(select(.id == 1001))[0].result.structuredContent.lines[] |
        select(startswith("gq "))' "$out" > "$scratch/$mode.rows"
    test "$(wc -l < "$scratch/$mode.rows" | tr -d '[:space:]')" -eq 18
    awk -v backend="$mode" -v OFS='\t' '{$1 = backend; print}' "$scratch/$mode.rows"
}

printf 'backend\tpeer\tdescriptors\tsubmit_edges\tdrain_edges\tpeer_at_submit\tpeer_at_drain\tchanged_generation\tpixel\n'
run_queue direct build/libgfx.o
run_queue seq "$scratch/libgfx-trial.o"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
