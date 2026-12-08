#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Run the stable workload set and write a complete versioned profile for each workload.
set -eu

build=$1
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
output=$build/native-profile
monitor=$build/cons32-monitor
mcp=$build/cons32-mcp
kernel=$build/kernel.c32n
disk_tool=$build/cons32-disk
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$output"

validate() {
    jq -e '.version == 1 and .active == false and .next_opcode == 256 and
        .dispatches > 0 and ([.opcodes[].dispatches] | add) == .dispatches and
        ([.opcodes[].clocks] | add) == .attributed_clocks and
        .end_clock - .start_clock == .leading_clocks + .attributed_clocks + .trailing_clocks' \
        "$1" >/dev/null
}

report() {
    validate "$scratch/$1.json"
    mv "$scratch/$1.json" "$output/$1.json"
    printf '%-7s ' "$1"
    jq -r '"\(.end_clock - .start_clock) edges, \(.dispatches) dispatches, \(.attributed_clocks) attributed"' \
        "$output/$1.json"
}

bare_metal() {
    "$monitor" --native "$2" --max-clocks 20000000 --profile "$scratch/$1.json" >"$scratch/$1.out"
    if ! grep -q '^Halted at ' "$scratch/$1.out" || ! grep -q " TOS=$3\$" "$scratch/$1.out"; then
        cat "$scratch/$1.out" >&2
        exit 1
    fi
    report "$1"
}

lisp_ready() {
    start "$1"
    keys 'run lisp --seed '
    clocks "$STEP_CLOCKS"
    keys '/LISP/BENCH.LSP\n'
    clocks 50000000
    clocks 45000000
    clocks 25000000
    screen
}

# Reuse the kernel MCP helpers to build each session's request frames.
INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"native-bench","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=45000000
STEP_CLOCKS=1000000
system_img=$scratch/disk.img
. "$here/../integration/kernel/session.sh"

run_lisp() {
    cp "$build/system.img" "$system_img"
    "$disk_tool" "$system_img" put "$here/lisp.lsp" /LISP/BENCH.LSP
    lisp_ready discover
    call task_list
    finish
    expect_lines 1 '/> run lisp --seed /LISP/BENCH.LSP' 'LISP>' 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    entry=$(jq -er 'select(.id == 2001).result.structuredContent.tasks[] | select(.name == "LISP").entry' "$out")
    "$build/ld-symbols" "$build/programs/LISP" >"$scratch/lisp-symbols"
    print_offset=$(awk '$3 == 1 && $5 == "lisp_print" { print $4 }' "$scratch/lisp-symbols")
    entry_offset=$(awk '$3 == 1 && $5 == "__cc_entry" { print $4 }' "$scratch/lisp-symbols")
    test -n "$print_offset" && test -n "$entry_offset"
    print_pc=$((entry + 0x$print_offset - 0x$entry_offset))

    # The second identical boot resolves the same ELF address. Time only evaluation,
    # from submitting Enter until the first dispatch of the result printer.
    lisp_ready measured
    keys '(profile-lisp 16)'
    clocks "$STEP_CLOCKS"
    call breakpoint_set "{\"address\":$print_pc}"
    call profile_start '{"mode":"exact"}'
    keys '\n'
    call run_until '{"clocks":50000000}'
    call profile_stop
    page=16
    while [ "$page" -lt 256 ]; do
        call profile_read "{\"from_opcode\":$page}"
        page=$((page + 16))
    done
    last_page=$((2000 + calls))
    call breakpoint_clear "{\"address\":$print_pc}"
    clocks "$STEP_CLOCKS"
    screen
    finish
    if ! jq -e --argjson pc "$print_pc" 'select(.id == 2003).result.structuredContent |
        .stop == "Breakpoint" and .state.native.ir_address == $pc' "$out" >/dev/null; then
        echo "Lisp result printer did not reach the breakpoint at $print_pc" >&2
        jq -c 'select(.id == 2003 or .id == 1002).result.structuredContent |
            {stop, address: .state.native.ir_address, lines}' "$out" >&2
        exit 1
    fi
    expect_lines 2 'LISP> (profile-lisp 16)' 'LISP>' '120'
    jq -s --argjson last_page "$last_page" '
        map(select(.id >= 2004 and .id <= $last_page).result.structuredContent) as $pages |
        $pages[0] + {opcodes: ([$pages[].opcodes[]] | unique_by(.opcode)), next_opcode: 256}' \
        "$out" >"$scratch/lisp.json"
    report lisp
}

bare_metal mix "$build/profile-mix.c32n" CBA6B6C8
bare_metal fib "$build/profile-fib.c32n" 00001A6D
bare_metal sound "$build/sound-channel.c32n" 00002001
run_lisp

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
