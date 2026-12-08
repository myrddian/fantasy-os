#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: debug.sh MCP KERNEL.c32n EXPORTS.c DISK-TOOL SYSTEM-IMG
# The kernel-aware MCP tools end to end (ADR 0011, "Testing"): crash_report, task_list and
# symbol_lookup on the real kernel and the system disk. An agent boots, lists the disk and runs a
# program, runs BADPTR, reads its crash and resolves its backtrace, checks that the shell still
# answers and that task_list agrees with ps, and patches PATCHME's data while it waits for a key.
set -eu

mcp=$1
kernel=$2
exports=$3
disk_tool=$4
system_img=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"debug-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000  # one command
FILL_CLOCKS=10000000 # loading FILL, which links the C library, and its 60 spawns
PATCHED=51966        # 0000CAFE

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

fail() {
    echo "debug: $*" >&2
    exit 1
}

# result N FILTER: call N's structured result passes the jq FILTER.
result() {
    jq -e -s "map(select(.id == 2000 + $1))[0].result.structuredContent | $2" "$out" >/dev/null ||
        fail "call $1: $(jq -s -c "map(select(.id == 2000 + $1))[0].result" "$out")"
}

value() {
    jq -s -r "map(select(.id == 2000 + $1))[0].result.structuredContent | $2" "$out"
}

print_index=$(grep '^    { "' "$exports" | grep -n '^    { "Print"' | cut -d : -f 1)
print_shim=$((0x2000 + 8 * (print_index - 1)))

# The steps. The lookups and the patch need addresses that only a run shows, so a first pass runs
# with stand-ins and the second with the addresses it found. The calls do not advance the machine,
# and it is deterministic, so both passes reach the same states.
steps() {
    start "$1"
    cmd 'ls /BIN'
    cmd 'run /BIN/TST/HELLO'
    cmd 'run /BIN/TST/BADPTR'
    call crash_report
    call symbol_lookup "{\"address\":$top}"
    call symbol_lookup "{\"address\":$pc}"
    call symbol_lookup '{"name":"Print"}'
    call symbol_lookup "{\"address\":$((print_shim + 4))}"
    cmd 'help'
    cmd 'ps'
    call task_list
    cmd 'run /BIN/TST/PATCHME'
    call crash_report
    call symbol_lookup "{\"address\":$top}"
    call symbol_lookup "{\"address\":$patch}"
    call memory_write "{\"address\":$patch,\"values\":[$PATCHED]}"
    keys 'x'
    clocks "$STEP_CLOCKS"
    screen
    finish
}

top=$print_shim
pc=$print_shim
patch=12582896 # 00BFFFF0, the last word of the page pool, which no task here uses
steps probe
top=$(value 1 '.crash.backtrace[0].address')
pc=$(value 1 '.crash.pc')
patch=$(jq -s -r 'map(select(.id == 1006))[0].result.structuredContent.lines[] |
    capture("^PATCHME value 00001234 at (?<a>[0-9a-f]{8})$").a' "$out")
[ -n "$patch" ] || fail "PATCHME did not show its word: $(jq -s -c 'map(select(.id == 1006))' "$out")"
patch=$((0x$patch))
steps debug

# shellcheck disable=SC2046
expect_lines 1 '/> ls /BIN' '/>' $("$disk_tool" "$system_img" ls /BIN | cut -f 1)
expect_lines 2 '/> run /BIN/TST/HELLO' '/>' "HELLO from HolyC32" "exit 0"
trap_pc=$(printf '%08x' "$pc")
expect_lines 3 '/> run /BIN/TST/BADPTR' '/>' "TRAP task 4 BADPTR: reason 12 at $trap_pc" "exit -1"

# The crash: reason 12, a bus error at 01000000, in task 4, with the CPU running on. The top of
# the backtrace, BADPTR's __cc_entry calling main, and the PC resolve into BADPTR's code.
result 1 '.kernel == true and .stopped == false and .delivery_in_progress == false and .trap == null and
    .cpu.fault == "None" and
    (.crash | .sequence == 1 and .task == 4 and .name == "BADPTR" and .reason == 12 and
        .fault_address == 16777216 and (.backtrace | length) >= 1 and
        (.backtrace[0].symbol | startswith("BADPTR+")) and (.pc_symbol | startswith("BADPTR+")))'
symbol=$(value 1 '.crash.backtrace[0].symbol')
result 2 ".name == \"BADPTR\" and .kind == \"Program\" and .task == 4 and .symbol == \"$symbol\" and
    .address == $top and .shim == 0 and .target + .offset == $top"
result 3 ".name == \"BADPTR\" and .symbol == \"$(value 1 '.crash.pc_symbol')\""
result 4 ".name == \"Print\" and .shim == $print_shim and .target >= 12582912 and .target < 14680064 and
    .withdrawn == false"
result 5 ".symbol == \"Print+4\" and .kind == \"Shim\" and .shim == $print_shim and .task == null"

# The shell still answers.
expect 4 '/> help' '.[0] == "Commands:"'

# task_list agrees with ps on the ids, names, priorities and pages. The states agree too, except
# for the shell, which was running when ps printed and now waits for a key, and idle, which then
# was ready.
jq -e -s '
    (map(select(.id == 1005))[0].result.structuredContent.lines) as $lines |
    ($lines | indices("/> ps") | last) as $i |
    [$lines[$i + 2:][] | select(test("^ *[0-9]")) |
        capture("^ *(?<id>[0-9]+) (?<state>[a-z]+) +(?<priority>[a-z]+) +(?<name>[^ ]+) +(?<pages>[0-9]+)$") |
        .id |= tonumber | .pages |= tonumber] as $ps |
    (map(select(.id == 2006))[0].result.structuredContent.tasks) as $tasks |
    ($ps | length) == 3 and
    ($ps | map({id, priority, name, pages})) == ($tasks | map({id, priority, name, pages})) and
    ([$ps[] | select(.name != "SHELL" and .name != "idle") | .state] ==
        [$tasks[] | select(.name != "SHELL" and .name != "idle") | .state]) and
    ($tasks[] | select(.name == "SHELL") | .state) == "blocked"
' "$out" >/dev/null || fail "task_list and ps differ: $(jq -s -c 'map(select(.id == 1005 or .id == 2006))' "$out")"

# The patch lands in PATCHME's code block, at the low end of the page pool, which starts at
# 00004000 and ends below the kernel at 00C00000 or above, and the value it prints after the key is
# the patched one.
[ "$patch" -ge 16384 ] && [ "$patch" -lt 12582912 ] || fail "PATCHME's word $patch is outside the pool's low end"
# BADPTR's block is free once it has crashed, so a lookup of its old top address no longer names it
# (it names PATCHME, or nothing, wherever the loader put PATCHME), a lookup of the word PATCHME
# shows names PATCHME, and the crash report still names BADPTR, as it was at the crash.
result 8 '.name != "BADPTR"'
result 9 '.name == "PATCHME" and .kind == "Program"'
result 7 ".crash.backtrace[0].symbol == \"$symbol\" and .crash.pc_symbol == \"$(value 1 '.crash.pc_symbol')\""
result 10 '.written == 1'
expect_lines 7 "PATCHME value 00001234 at $(printf '%08x' "$patch")" '/>' "PATCHME value 0000cafe" "exit 0"

# With all 64 tasks live (FILL and its threads), task_list still fits under the reply cap.
start full
keys 'run /BIN/TST/FILL &\n'
clocks "$FILL_CLOCKS"
call task_list
finish
result 1 '(.tasks | length) == 64 and ([.tasks[].id] == [range(64)])'

# Without a kernel, crash_report shows the CPU alone, and the other two are tool errors. Bad
# arguments are tool errors too.
# none TOOL ARGUMENTS: one tool call in a session with no program.
none() {
    printf '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"%s","arguments":%s}}\n' "$1" "$2"
}
{
    echo "$INIT"
    none crash_report '{}'
    none task_list '{}'
    none symbol_lookup '{"name":"Print"}'
    none symbol_lookup '{}'
    none symbol_lookup '{"name":"","address":0}'
    none task_list '{"x":1}'
} | "$mcp" >"$scratch/none.json" || fail "cons32-mcp failed without a program"
jq -e -s '
    map(select(.id == 3) | .result) as $r |
    ($r | length) == 6 and
    ($r[0] | .isError == false and .structuredContent.kernel == false and .structuredContent.crash == null and
        (.structuredContent.kernel_error | test("magic C32K")) and .structuredContent.cpu.phase != null) and
    ($r[1:3] | all(.isError == true and (.content[0].text | test("magic C32K")))) and
    ($r[3:5] | all(.isError == true and (.content[0].text | test("non-empty name or an address")))) and
    ($r[5] | .isError == true and .content[0].text == "This tool accepts no arguments")
' "$scratch/none.json" >/dev/null || fail "without a kernel: $(cat "$scratch/none.json")"

echo "debug: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
