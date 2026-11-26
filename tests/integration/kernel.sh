#!/bin/sh
# Usage: kernel.sh MCP MONITOR CC KERNEL.c32n KERNEL-TEST.c32n EXPORTS.c
# The real kernel boots in cons32-mcp and its records are read back from RAM (spec/abi/kernel-v1.md).
# The test kernel runs its unit tests in the monitor and halts with TOS 600D when all pass. A third
# build, with tests/integration/kernel/panic_main.c as its KernelMain, checks Panic.
set -eu

mcp=$1
monitor=$2
cc=$3
kernel=$4
test_kernel=$5
exports=$6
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
BOOT='{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":5000000}}}'
INFO_BLOCK=4194048 # 003FFF00
SHIM_BLOCK=4194304 # 00400000
JMP=14

# Boots the real kernel, then sends the requests given as arguments, one per line.
boot_session() {
    {
        echo "$INIT"
        echo "$BOOT"
        printf '%s\n' "$@"
    } | "$mcp" "$kernel"
}

# Session 1: the banner and the info block.
boot_session \
    '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"console_read"}}' \
    "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$INFO_BLOCK,\"count\":10}}}" \
    '{"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"cpu_inspect"}}' \
    >"$scratch/boot.json"
jq -e -s '
    (map(select(.id != null)) | map({key: (.id|tostring), value: .}) | from_entries) as $r |
    ($r["2"].result.isError == false) and
    ($r["3"].result.structuredContent.lines[0] == "CONS-32 kernel 1") and
    ($r["4"].result.structuredContent.values | .[0] == 1261581123 and .[1] == 1 and
        .[4] == 64 and .[8] == 0 and .[9] == 0)
' "$scratch/boot.json" >/dev/null || fail "banner or info block wrong: $(cat "$scratch/boot.json")"

# The kernel left the default stacks at boot and idles on slot 0: data stack 00E00000-00E04000,
# return stack 00F00000-00F04000.
jq -e -s '
    .[] | select(.id == 5) | .result.structuredContent.native |
    .ds_limit == 14680064 and .ds_base == 14696448 and .dsp >= .ds_limit and .dsp <= .ds_base and
    .rs_limit == 15728640 and .rs_base == 15745024 and .rsp >= .rs_limit and .rsp < .rs_base
' "$scratch/boot.json" >/dev/null || fail "kernel is not on slot 0: $(jq -s -c '.[] | select(.id == 5)' "$scratch/boot.json")"

info=$(jq -s -c '.[] | select(.id == 4) | .result.structuredContent.values' "$scratch/boot.json")
symbols=$(printf '%s' "$info" | jq '.[5]')
count=$(printf '%s' "$info" | jq '.[6]')
capacity=$(printf '%s' "$info" | jq '.[7]')

# The table length and first name come from the export table's source, independently of the kernel.
want_count=$(grep -c '^    { "' "$exports")
want_first=$(grep -m 1 '^    { "' "$exports" | sed 's/^    { "\([^"]*\)".*/\1/')
[ "$count" -eq "$want_count" ] || fail "symbol count $count, export table has $want_count"
[ "$capacity" -ge "$count" ] || fail "symbol capacity $capacity below count $count"

# Session 2: the first symbol entry and its shim.
boot_session \
    "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$symbols,\"count\":8}}}" \
    "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"memory_read\",\"arguments\":{\"address\":$SHIM_BLOCK,\"count\":2}}}" \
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

# The test kernel: every unit test passes and the kernel halts with 600D.
status=0
"$monitor" --native "$test_kernel" --max-clocks 50000000 --text "$scratch/screen.txt" \
    >"$scratch/run.out" 2>"$scratch/run.err" || status=$?
[ "$status" -eq 0 ] || fail "test kernel run failed: $(cat "$scratch/run.err")"
grep -q '^Halted at ' "$scratch/run.out" || fail "test kernel did not halt: $(cat "$scratch/run.out")"
if grep -q '^FAIL ' "$scratch/screen.txt"; then
    fail "test kernel failures: $(grep '^FAIL ' "$scratch/screen.txt")"
fi
grep -q ' TOS=0000600D$' "$scratch/run.out" || fail "test kernel did not halt with 600D: $(cat "$scratch/screen.txt")"
for name in pages_lowest_run pages_exhaustion pages_free_realloc pages_free_middle \
    sym_shim_jumps sym_export_duplicate sym_withdraw sym_reexport sym_invalid sym_name sym_info_count; do
    grep -q "^PASS $name\$" "$scratch/screen.txt" || fail "test $name did not pass"
done

# Panic: abort, called through its shim, prints the message and halts with TOS 50414E43.
kernel_dir=$(dirname "$exports")
# shellcheck disable=SC2046
"$cc" --isa=3 -nostart -I "$kernel_dir/include" -o "$scratch/panic.c32n" \
    $(ls "$kernel_dir"/*.c | grep -v '/main\.c$') "$here/kernel/panic_main.c" ||
    fail "panic kernel did not compile"
"$monitor" --native "$scratch/panic.c32n" --max-clocks 5000000 --text "$scratch/panic.txt" \
    >"$scratch/panic.out" 2>&1 || fail "panic kernel run failed: $(cat "$scratch/panic.out")"
grep -q ' TOS=50414E43$' "$scratch/panic.out" || fail "panic did not halt with 50414E43: $(cat "$scratch/panic.out")"
grep -q '^PANIC: abort *$' "$scratch/panic.txt" || fail "panic message missing: $(cat "$scratch/panic.txt")"

echo "kernel: all tests passed"
