#!/bin/sh
# Usage: kernel.sh MCP MONITOR CC KERNEL.c32n KERNEL-TEST.c32n EXPORTS.c DISK-TOOL SYSTEM-IMG LD MAKE
#        KERNEL-PANIC.c32n KERNEL.o
# The real kernel boots in cons32-mcp and its records are read back from RAM (spec/abi/kernel-v2.md).
# The test kernel runs its unit tests in the monitor on a disk image and halts with TOS 600D when
# all pass, and kernel/fat.sh checks the image it leaves. The image is the system disk, whose /BIN/TST
# programs the load tests run, filled up for the fat tests. fat.sh checks it once on a checkpoint
# run that skips the full-disk fill, then on the full run. A third kernel, KERNEL-PANIC.c32n, with
# tests/integration/kernel/panic_main.c as its KernelMain, checks Panic on a double free. Last,
# kernel/shell.sh drives the shell on the real kernel with the system disk, kernel/console_api.sh
# and kernel/boot_config.sh check programs' console calls and session boot, and kernel/debug.sh
# runs the kernel-aware MCP tools (crash_report, task_list and symbol_lookup) end to end.
# kernel/boot_stage.sh checks where the boot stage places the kernel object, KERNEL.o, and that it
# refuses one with a foreign import.
# kernel/pool.sh loads a 5 MiB program file and runs CC and LD at once. kernel/cc_ld.sh compiles,
# links and runs a program with /BIN/CC and /BIN/LD, and kernel/make.sh builds it with /BIN/MAKE.
set -eu

mcp=$1
monitor=$2
cc=$3
kernel=$4
test_kernel=$5
exports=$6
disk_tool=$7
system_img=$8
ld=$9
host_make=${10}
panic_kernel=${11}
kernel_object=${12}
here=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "kernel: $*" >&2
    exit 1
}

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"kernel-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT='{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":15000000}}}'
INFO_BLOCK=4096 # 00001000
SHIM_BLOCK=8192 # 00002000
JMP=14

# Boots the real kernel, then sends the requests given as arguments, one per line.
boot_session() {
    {
        echo "$INIT"
        echo "$BOOT"
        printf '%s\n' "$@"
    } | "$mcp" "$kernel"
}

# Session 1: the banner, the missing-disk messages and the info block, version 2 with the layout of
# 16 MiB: the pool from 00004000 to the kernel, which starts on a page below the stack slots, and
# the shim block at 00002000.
boot_session \
    '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"console_read"}}' \
    "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$INFO_BLOCK,\"count\":14}}}" \
    '{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"cpu_inspect"}}' \
    >"$scratch/boot.json"
jq -e -s '
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["2"].result.isError == false) and
    ($r["3"].result.structuredContent.lines[0:4] == ["CONS-32 kernel 2", "disk: not mounted, error -8",
        "session: cannot read /SYS/BOOT.CFG, error -8; running /BIN/SHELL",
        "error: /BIN/SHELL did not start, error -8"]) and
    ($r["4"].result.structuredContent.values | .[0] == 1261581123 and .[1] == 2 and
        .[4] == 64 and .[8] == 0 and .[9] >= 1 and .[9] <= 93 and .[10] == 16384 and
        .[11] % 4096 == 0 and .[11] > 16384 and .[11] < 14680064 and .[12] == 16777216 and
        .[13] == $shim)
' --argjson shim "$SHIM_BLOCK" "$scratch/boot.json" >/dev/null || fail "banner or info block wrong: $(cat "$scratch/boot.json")"

# These sessions have no disk, so the kernel task finds no shell to run and ends. After 15,000,000
# clocks, the boot stage's copy of the kernel included, the timer has ticked at most 93 times
# (every 160,000 edges), and the idle task (id 0) runs. It left the default stacks at boot and
# idles on slot 0: data stack 00E00000-00E04000, return stack 00F00000-00F04000.
jq -e -s '
    .[] | select(.id == 5) | .result.structuredContent.native |
    .ds_limit == 14680064 and .ds_base == 14696448 and .dsp >= .ds_limit and .dsp <= .ds_base and
    .rs_limit == 15728640 and .rs_base == 15745024 and .rsp >= .rs_limit and .rsp < .rs_base
' "$scratch/boot.json" >/dev/null || fail "kernel is not on slot 0: $(jq -s -c '.[] | select(.id == 5)' "$scratch/boot.json")"

info=$(jq -s -c '.[] | select(.id == 4) | .result.structuredContent.values' "$scratch/boot.json")
crash=$(printf '%s' "$info" | jq '.[2]')
tasks=$(printf '%s' "$info" | jq '.[3]')
symbols=$(printf '%s' "$info" | jq '.[5]')
count=$(printf '%s' "$info" | jq '.[6]')
capacity=$(printf '%s' "$info" | jq '.[7]')

# The table length and first name come from the export table's source, independently of the kernel.
want_count=$(grep -c '^    { "' "$exports")
want_first=$(grep -m 1 '^    { "' "$exports" | sed 's/^    { "\([^"]*\)".*/\1/')
[ "$count" -eq "$want_count" ] || fail "symbol count $count, export table has $want_count"
[ "$capacity" -ge "$count" ] || fail "symbol capacity $capacity below count $count"

# Session 2: the first symbol entry and its shim, the first two task table entries and the crash
# record.
boot_session \
    "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$symbols,\"count\":8}}}" \
    "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$SHIM_BLOCK,\"count\":2}}}" \
    "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$tasks,\"count\":32}}}" \
    "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$crash,\"count\":1}}}" \
    >"$scratch/symbols.json"
jq -e -s --arg first "$want_first" --argjson shim "$SHIM_BLOCK" --argjson jmp "$JMP" '
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["3"].result.structuredContent.values) as $entry |
    ($r["4"].result.structuredContent.values) as $code |
    ([$entry[0:6][] | (. % 256), ((. / 256 | floor) % 256), ((. / 65536 | floor) % 256),
        ((. / 16777216 | floor) % 256)] | map(select(. != 0)) | implode) == $first and
    $entry[6] == $shim and
    $entry[7] != 0 and
    $code == [$jmp, $entry[7]]
' "$scratch/symbols.json" >/dev/null || fail "first symbol or its shim wrong: $(cat "$scratch/symbols.json")"

# Task 0 is "idle" and running (state 2). Task 1 was "kernel", at system priority on the system
# heap, and has ended with exit code 0, so its entry is free (state 0). No trap was delivered.
jq -e -s '
    def name: [.[] | (. % 256), ((. / 256 | floor) % 256), ((. / 65536 | floor) % 256),
        ((. / 16777216 | floor) % 256)] | map(select(. != 0)) | implode;
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["5"].result.structuredContent.values) as $t |
    $t[0] == 0 and $t[1] == 2 and ($t[3:7] | name) == "idle" and
    $t[16] == 1 and $t[17] == 0 and $t[18] == 0 and ($t[19:23] | name) == "kernel" and
    $t[23] == 0 and $t[25] == 0 and $t[26] == 0 and
    $r["6"].result.structuredContent.values == [0]
' "$scratch/symbols.json" >/dev/null || fail "task table or crash record wrong: $(cat "$scratch/symbols.json")"

# The test kernel: every unit test passes and the kernel halts with 600D. The PASS lines of the
# first tests scroll off the 30-line screen, so the verdict is the TOS and the summary line, whose
# count must match the test table (kernel/test/main_test.c, one entry per line). The trap and load
# tests run last, so their lines are on the final screen.
want_tests=$(grep -c '^    { "' "$(dirname "$exports")/test/main_test.c")

# A first run on a checkpoint image skips the fill and checks the image before it.
sh "$here/kernel/fat.sh" checkpoint "$disk_tool" "$system_img" "$scratch/disk.img"
"$monitor" --native "$test_kernel" --max-clocks 400000000 --text "$scratch/screen.txt" \
    --disk "$scratch/disk.img" --disk-out "$scratch/disk-out.img" >"$scratch/run.out" 2>&1 ||
    fail "checkpoint run failed: $(cat "$scratch/run.out")"
grep -q ' TOS=0000600D$' "$scratch/run.out" || fail "checkpoint run did not pass: $(cat "$scratch/screen.txt")"
sh "$here/kernel/fat.sh" compare-checkpoint "$disk_tool" "$system_img" "$scratch/expected.img" \
    "$scratch/disk-out.img"

sh "$here/kernel/fat.sh" prepare "$disk_tool" "$system_img" "$scratch/disk.img"
status=0
"$monitor" --native "$test_kernel" --max-clocks 400000000 --text "$scratch/screen.txt" \
    --disk "$scratch/disk.img" --disk-out "$scratch/disk-out.img" \
    >"$scratch/run.out" 2>"$scratch/run.err" || status=$?
[ "$status" -eq 0 ] || fail "test kernel run failed: $(cat "$scratch/run.err")"
grep -q '^Halted at ' "$scratch/run.out" || fail "test kernel did not halt: $(cat "$scratch/run.out")"
if grep -q '^FAIL ' "$scratch/screen.txt"; then
    fail "test kernel failures: $(cat "$scratch/screen.txt")"
fi
grep -q "^TESTS $want_tests FAILED 0 *\$" "$scratch/screen.txt" ||
    fail "test kernel summary is not TESTS $want_tests FAILED 0: $(cat "$scratch/screen.txt")"
grep -q ' TOS=0000600D$' "$scratch/run.out" || fail "test kernel did not halt with 600D: $(cat "$scratch/screen.txt")"
for name in trap_divide trap_console; do
    grep -q "^PASS $name *\$" "$scratch/screen.txt" || fail "test $name did not pass"
done
sh "$here/kernel/fat.sh" compare "$disk_tool" "$system_img" "$scratch/expected.img" "$scratch/disk-out.img"
# The two trap tests print the kernel's trap lines, and the task after the console trap prints.
grep -q '^TRAP task [0-9]* divider: reason 9 at [0-9a-f]\{8\} *$' "$scratch/screen.txt" ||
    fail "no trap line for the division by zero: $(cat "$scratch/screen.txt")"
grep -q '^TRAP task [0-9]* badputs: reason 12 at [0-9a-f]\{8\} *$' "$scratch/screen.txt" ||
    fail "no trap line for the console bus error: $(cat "$scratch/screen.txt")"
grep -q '^console ok *$' "$scratch/screen.txt" || fail "the console failed after a trap in it"
# The programs from /BIN/TST: HELLO prints, the loads of MISSING and DUPE name the symbol and BADPTR
# traps.
grep -q '^HELLO from HolyC32 *$' "$scratch/screen.txt" || fail "HELLO did not print: $(cat "$scratch/screen.txt")"
grep -q '^TaskRun: unresolved symbol NoSuchCall *$' "$scratch/screen.txt" ||
    fail "no unresolved symbol message for MISSING: $(cat "$scratch/screen.txt")"
grep -q '^TaskRun: symbol TaskYield is exported already *$' "$scratch/screen.txt" ||
    fail "no exported symbol message for DUPE: $(cat "$scratch/screen.txt")"
grep -q '^TRAP task [0-9]* BADPTR: reason 12 at [0-9a-f]\{8\} *$' "$scratch/screen.txt" ||
    fail "no trap line for BADPTR: $(cat "$scratch/screen.txt")"
# ARGV prints its argc and argv: once without arguments and once given "a  b   c".
grep -q '^ARGV 1 /BIN/TST/ARGV *$' "$scratch/screen.txt" || fail "ARGV without arguments: $(cat "$scratch/screen.txt")"
grep -q '^ARGV 4 /bin/tst/argv a b c *$' "$scratch/screen.txt" ||
    fail "ARGV with arguments: $(cat "$scratch/screen.txt")"
for name in load_hello load_args load_export load_missing load_badptr load_errors elf_parse_checks load_exhaustion \
    load_threads load_argv_edges load_argv_pointers load_heap_sizes load_heap_request load_argv; do
    grep -q "^PASS $name *\$" "$scratch/screen.txt" || fail "test $name did not pass"
done

# Panic: a second PagesFree of the same page prints the message and halts with TOS 50414E43.
"$monitor" --native "$panic_kernel" --max-clocks 20000000 --text "$scratch/panic.txt" \
    >"$scratch/panic.out" 2>&1 || fail "panic kernel run failed: $(cat "$scratch/panic.out")"
grep -q ' TOS=50414E43$' "$scratch/panic.out" || fail "panic did not halt with 50414E43: $(cat "$scratch/panic.out")"
grep -q '^PANIC: PagesFree: page not allocated *$' "$scratch/panic.txt" ||
    fail "panic message missing: $(cat "$scratch/panic.txt")"

# The shell on the real kernel and the system disk.
sh "$here/kernel/shell.sh" "$mcp" "$kernel" "$exports" "$disk_tool" "$system_img"

# Programs' input events and console calls, and session boot from /SYS/BOOT.CFG.
sh "$here/kernel/console_api.sh" "$mcp" "$kernel" "$system_img"
sh "$here/kernel/boot_config.sh" "$mcp" "$kernel" "$disk_tool" "$system_img"

# The kernel-aware MCP tools on the real kernel and the system disk.
sh "$here/kernel/debug.sh" "$mcp" "$kernel" "$exports" "$disk_tool" "$system_img"

# The kernel object's symbols in the MCP tools (--symbols).
sh "$here/kernel/symbols.sh" "$mcp" "$kernel" "$kernel_object" "$system_img"

# The boot stage on 16 and 32 MiB, and its refusal of a foreign import.
sh "$here/kernel/boot_stage.sh" "$mcp" "$monitor" "$cc" "$ld" "$kernel" "$kernel_object" "$exports" \
    "$system_img"

# The page pool: a 5 MiB program file, and CC and LD at once on 16 MiB.
sh "$here/kernel/pool.sh" "$mcp" "$kernel" "$disk_tool" "$system_img"

# The compiler and ld on CONS-32, against the host's cons32cc and cons32-ld.
sh "$here/kernel/cc_ld.sh" "$mcp" "$monitor" "$kernel" "$cc" "$ld" "$disk_tool" "$system_img"

# make on CONS-32 builds the same program from /SRC/T/MAKEFILE, against the host's make.
sh "$here/kernel/make.sh" "$mcp" "$kernel" "$system_img" "$host_make" "$cc" "$ld"

echo "kernel: all tests passed"
