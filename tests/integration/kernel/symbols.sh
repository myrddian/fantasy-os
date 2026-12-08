#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: symbols.sh MCP KERNEL.c32n KERNEL.o SYSTEM-IMG OTHER.o
# cons32-mcp --symbols KERNEL.o names the kernel's functions that it does not export. On 16 and
# 32 MiB, symbol_lookup finds the static boot (the idle loop) and the scheduler's take_highest by
# name, and an address inside each resolves to it with kind Kernel. Without --symbols the names
# are unknown and take_highest's address resolves to an export below it, as before; boot's to
# none, since nothing the kernel exports lies below it. A --symbols file
# that is not a packed ELF v2 object is a usage error that names the file. OTHER.o, the object of another
# kernel, places nothing, and cons32-mcp says so once.
set -eu

mcp=$1
kernel=$2
kernel_object=$3
system_img=$4
other_object=$5
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"symbols-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
BOOT_CLOCKS=21000000 # Packed boot has placed the kernel and written the info block; a run-length
# budget, about twice the 10,500,000 clocks the boot takes with main's stack-resident locals (eb91095)

fail() {
    echo "symbols: $*" >&2
    exit 1
}

# session OUT RAM-MIB ARGUMENTS... [-- ADDRESS...]: boots on RAM-MIB MiB with cons32-mcp's
# ARGUMENTS and looks up boot and take_highest, then each ADDRESS.
session() {
    out=$1
    ram=$2
    shift 2
    lookups=$(printf '{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"symbol_lookup","arguments":{"name":"%s"}}}\n' \
        2001 boot 2002 take_highest)
    n=2003
    for address in $addresses; do
        lookups=$lookups$(printf '\n{"jsonrpc":"2.0","id":%d,"method":"tools/call","params":{"name":"symbol_lookup","arguments":{"address":%d}}}' \
            "$n" "$address")
        n=$((n + 1))
    done
    printf '%s\n{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"run_until","arguments":{"clocks":%d}}}\n%s\n' \
        "$INIT" "$BOOT_CLOCKS" "$lookups" |
        "$mcp" "$kernel" --disk "$system_img" --ram-mib "$ram" "$@" >"$out" || fail "cons32-mcp failed"
}

result() {
    jq -e -s "map(select(.id == $2))[0].result | $3" "$1" >/dev/null ||
        fail "$1 call $2: $(jq -s -c "map(select(.id == $2))[0].result" "$1")"
}

for ram in 16 32; do
    addresses=
    session "$scratch/names$ram.json" "$ram" --symbols "$kernel_object"
    result "$scratch/names$ram.json" 2001 '.isError == false and .structuredContent.name == "boot" and
        .structuredContent.shim == 0 and .structuredContent.withdrawn == false'
    result "$scratch/names$ram.json" 2002 '.isError == false and .structuredContent.name == "take_highest"'
    boot=$(jq -s 'map(select(.id == 2001))[0].result.structuredContent.target' "$scratch/names$ram.json")
    take=$(jq -s 'map(select(.id == 2002))[0].result.structuredContent.target' "$scratch/names$ram.json")
    addresses="$((boot + 16)) $((take + 8))"

    session "$scratch/with$ram.json" "$ram" --symbols "$kernel_object"
    result "$scratch/with$ram.json" 2003 ".structuredContent | .symbol == \"boot+16\" and .kind == \"Kernel\" and
        .shim == 0 and .target == $boot"
    result "$scratch/with$ram.json" 2004 ".structuredContent | .symbol == \"take_highest+8\" and .kind == \"Kernel\""

    session "$scratch/without$ram.json" "$ram"
    for call in 2001 2002; do
        result "$scratch/without$ram.json" "$call" '.isError == true and (.content[0].text | startswith("No symbol"))'
    done
    # The private boot routine precedes the first export in the kernel's .text.
    result "$scratch/without$ram.json" 2003 '.isError == true and (.content[0].text | startswith("No symbol"))'
    result "$scratch/without$ram.json" 2004 '.structuredContent | .kind == "Function" and .shim > 0 and
        .name != "take_highest"'
done

# A stale object: build/kernel-panic.o, the kernel with tests/integration/kernel/panic_main.c in
# place of main.c, is the size of build/kernel.o in pages today, so only its exports tell it apart:
# the functions linked after main.c lie elsewhere. Lookups by name fail as without --symbols, and
# the one message comes however many calls there are.
addresses=
session "$scratch/stale.json" 16 --symbols "$other_object" 2>"$scratch/stale.err"
for call in 2001 2002; do
    result "$scratch/stale.json" "$call" '.isError == true and (.content[0].text | startswith("No symbol"))'
done
[ "$(cat "$scratch/stale.err")" = "--symbols: the kernel object is not the running kernel's; kernel names come from its exports" ] ||
    fail "no single message for a stale object: $(cat "$scratch/stale.err")"

# A text file is rejected before the session starts, with a usage error naming the file.
printf 'not an object\n' >"$scratch/symbols.txt"
status=0
"$mcp" "$kernel" --symbols "$scratch/symbols.txt" </dev/null >"$scratch/text.out" 2>"$scratch/text.err" || status=$?
[ "$status" -eq 2 ] || fail "a text --symbols file exited with $status"
grep -q "^$scratch/symbols.txt: not a CONS-32 packed ELF v2 object$" "$scratch/text.err" ||
    fail "the usage error does not name the file: $(cat "$scratch/text.err")"
grep -q '^Usage: cons32-mcp ' "$scratch/text.err" || fail "no usage line: $(cat "$scratch/text.err")"

echo "symbols: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
