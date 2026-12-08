#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: gfx-text.sh [LIBGFX-OBJECT]
# Raster text on the 1024 × 768 page: gfx_text against Blitter v2 expand, synchronous and queued.
# A measurement for docs/research/perf-log.md, never a test. Run from the repository root after
# `make build/cons32-mcp build/kernel.c32n build/system.img build/libgfx.o build/libc.o`.
set -eu

mcp=build/cons32-mcp
kernel=build/kernel.c32n
system_img=build/system.img
libgfx=${1:-build/libgfx.o}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"text-bench","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=50000000
# shellcheck source=tests/integration/kernel/session.sh
. tests/integration/kernel/session.sh

build/cons32cc --isa=6 -I kernel/include -o "$scratch/gtext.o" tests/benchmarks/gfx-text.c
build/cons32-ld --libc build/libc.o -o "$scratch/GTEXT" "$scratch/gtext.o" "$libgfx"
cp "$system_img" "$scratch/gtext.img"
build/cons32-disk "$scratch/gtext.img" put "$scratch/GTEXT" /BIN/GTEXT

start gtext
keys 'run /BIN/GTEXT\n'
clocks "$STEP_CLOCKS"
clocks "$STEP_CLOCKS"
screen
finish "$scratch/gtext.img"

jq -r -s 'map(select(.id == 1001))[0].result.structuredContent.lines[] | select(startswith("gt "))' \
    "$out" > "$scratch/rows"
grep -q '^gt end' "$scratch/rows" || fail "no end row: $(cat "$scratch/rows")"
printf 'case\tedges\textra\n'
grep -v '^gt end' "$scratch/rows" | awk -v OFS='\t' '{print $2, $3, $4}'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
