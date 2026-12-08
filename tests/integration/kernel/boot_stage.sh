#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: boot_stage.sh MCP MONITOR CC LD KERNEL.c32n KERNEL.o EXPORTS.c SYSTEM-IMG
# The boot stage (spec/abi/elf-v1.md#the-kernel-object) places the kernel object at the top of RAM.
# On 16 MiB the kernel's TaskRun lies in 00C00000-00DFFFFF, below the stack slots, on 32 MiB in
# 01C00000-01DFFFFF and on 64 MiB in 03C00000-03DFFFFF, where the shell still runs. On each, info
# block v2 (spec/abi/kernel-v2.md) gives the layout: the pool from 00004000 to the kernel's first
# page, at the same distance below the top of RAM on all three, the RAM size and the shim block at 00002000. A kernel object with an import other than the
# layout names makes the boot stage halt with TOS 424F4F54 and name the import.
set -eu

mcp=$1
monitor=$2
cc=$3
ld=$4
kernel=$5
kernel_object=$6
exports=$7
system_img=$8
root=$(dirname "$0")/../../..
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"boot-stage-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=5000000  # one command

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

fail() {
    echo "boot_stage: $*" >&2
    exit 1
}

# finish RAM-MIB: sends the session to cons32-mcp on a RAM of RAM-MIB MiB.
finish() {
    "$mcp" "$kernel" --disk "$system_img" --ram-mib "$1" <"$requests" >"$out" || fail "cons32-mcp failed"
    jq -e -s 'all(.[]; .error == null and (.result.isError // false) == false)' "$out" >/dev/null ||
        fail "a request failed: $(jq -s -c 'map(select(.error != null or .result.isError == true))' "$out")"
}

index=$(grep '^    { "' "$exports" | grep -n '^    { "TaskRun"' | cut -d : -f 1)
shim=$((0x2000 + 8 * (index - 1)))

# check_ram MIB LOW HIGH: on MIB MiB the shell runs, sym TaskRun names its shim, peek names the
# RAM's range for the first address past it, TaskRun's
# target lies in LOW to HIGH - 1 and the info block gives the layout. Sets kernel_below to the
# kernel's distance below the top of RAM.
check_ram() {
    start "ram$1"
    cmd 'sym TaskRun'
    cmd "peek $(printf '%x' $(($1 * 1048576)))"
    call symbol_lookup '{"name":"TaskRun"}'
    call memory_read '{"address":4096,"count":14}'
    finish "$1"
    expect_lines 1 '/> sym TaskRun' '/>' "TaskRun $(printf '%08x' "$shim")"
    expect_lines 2 "/> peek $(printf '%x' $(($1 * 1048576)))" '/>' \
        "error: address $(printf '%08x' $(($1 * 1048576))) is outside RAM (00000000 to $(printf '%08x' $(($1 * 1048576 - 1))))"
    jq -e -s --argjson shim "$shim" --argjson low "$2" --argjson high "$3" '
        map(select(.id == 2001))[0].result.structuredContent |
        .name == "TaskRun" and .shim == $shim and .target >= $low and .target < $high
    ' "$out" >/dev/null ||
        fail "TaskRun on $1 MiB: $(jq -s -c 'map(select(.id == 2001))[0].result' "$out")"
    jq -e -s --argjson ram "$(($1 * 1048576))" '
        (map(select(.id == 2001))[0].result.structuredContent.target) as $target |
        map(select(.id == 2002))[0].result.structuredContent.values |
        .[1] == 2 and .[10] == 16384 and .[11] % 4096 == 0 and .[11] <= $target and
        .[12] == $ram and .[13] == 8192
    ' "$out" >/dev/null ||
        fail "info block on $1 MiB: $(jq -s -c 'map(select(.id == 2002))[0].result' "$out")"
    pool_end=$(jq -s 'map(select(.id == 2002))[0].result.structuredContent.values[11]' "$out")
    kernel_below=$(($1 * 1048576 - pool_end))
}

check_ram 16 12582912 14680064 # 00C00000-00DFFFFF
below16=$kernel_below
for ram in 32 64; do
    check_ram "$ram" $(((ram - 4) * 1048576)) $(((ram - 2) * 1048576)) # 01C00000-01DFFFFF on 32 MiB
    [ "$kernel_below" -eq "$below16" ] ||
        fail "the kernel is $below16 bytes below the top of 16 MiB and $kernel_below below $ram MiB"
done
# The stack slots, 2 MiB, and the system heap, 1 MiB, lie above the kernel's first page.
[ "$below16" -gt 3145728 ] || fail "the kernel is only $below16 bytes below the top of RAM"

# A kernel object that imports NoSuchKernelImport.
printf 'extern int NoSuchKernelImport;\nint boot_stage_probe(void) { return NoSuchKernelImport; }\n' \
    >"$scratch/import.c"
"$cc" --isa=6 -nostart -o "$scratch/import.o" "$scratch/import.c" || fail "the probe did not compile"
"$ld" --nostdlib -o "$scratch/kernel.o" "$kernel_object" "$scratch/import.o" || fail "the probe did not link"
sh "$root/scripts/words2c.sh" "$scratch/kernel.o" >"$scratch/kernel_object.c"
"$cc" --compile-all --isa=6 -I "$root/kernel/include" -I "$root/kernel" -o "$scratch/bad.c32n" \
    "$root/boot/stage.c" "$root/kernel/elf.c" "$root/kernel/reloc.c" "$root/compiler/elf_text.c" \
    "$scratch/kernel_object.c" ||
    fail "the boot stage did not compile"
"$monitor" --native "$scratch/bad.c32n" --max-clocks 50000000 --text "$scratch/bad.txt" \
    >"$scratch/bad.out" 2>&1 || fail "the bad kernel run failed: $(cat "$scratch/bad.out")"
grep -q ' TOS=424F4F54$' "$scratch/bad.out" || fail "the boot stage did not halt with BOOT: $(cat "$scratch/bad.out")"
grep -q '^boot: undefined symbol NoSuchKernelImport *$' "$scratch/bad.txt" ||
    fail "no boot message for the import: $(cat "$scratch/bad.txt")"

echo "boot_stage: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
