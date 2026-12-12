#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: kernel_v2.sh MONITOR KERNEL-TEST.c32n DISK-TOOL SYSTEM-IMG MAIN-TEST.c
# The test kernel's suite on a Graphics V2 machine (spec/abi/kernel-v9.md#detection): the kernel
# binds its device layer to V2 at boot, every test passes or reports `skipped on V2`, and no task
# traps the kernel. The tests marked V1_ONLY in MAIN-TEST.c drive registers peripherals v14
# retires; the kernel prints their count. kernel.sh runs the same suite on a V1 machine.
set -eu

monitor=$1
test_kernel=$2
disk_tool=$3
system_img=$4
main_test=$5
here=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "kernel v2: $*" >&2
    exit 1
}

want_tests=$(grep -c '^    { "' "$main_test")
want_skipped=$(grep -c '^    { ".*, V1_ONLY },' "$main_test")
[ "$want_skipped" -gt 0 ] || fail "no test is marked V1_ONLY in $main_test"

sh "$here/kernel/fat.sh" prepare "$disk_tool" "$system_img" "$scratch/disk.img"
status=0
"$monitor" --native "$test_kernel" --graphics v2 --max-clocks 1200000000 --text "$scratch/screen.txt" \
    --disk "$scratch/disk.img" --disk-out "$scratch/disk-out.img" \
    >"$scratch/run.out" 2>"$scratch/run.err" || status=$?
[ "$status" -eq 0 ] || fail "test kernel run failed: $(cat "$scratch/run.err") $(cat "$scratch/screen.txt")"
grep -q '^Halted at ' "$scratch/run.out" || fail "test kernel did not halt: $(cat "$scratch/screen.txt")"
if grep -q '^FAIL ' "$scratch/screen.txt"; then
    fail "test kernel failures: $(cat "$scratch/screen.txt")"
fi
if grep -q '^TRAP task [0-9]* kernel:' "$scratch/screen.txt"; then
    fail "the kernel task trapped: $(cat "$scratch/screen.txt")"
fi
grep -q "^SKIPPED $want_skipped on V2 *\$" "$scratch/screen.txt" ||
    fail "the kernel did not skip $want_skipped V1 tests: $(cat "$scratch/screen.txt")"
grep -q "^TESTS $want_tests FAILED 0 *\$" "$scratch/screen.txt" ||
    fail "test kernel summary is not TESTS $want_tests FAILED 0: $(cat "$scratch/screen.txt")"
grep -q ' TOS=0000600D$' "$scratch/run.out" || fail "test kernel did not halt with 600D"
echo "kernel v2: $want_tests tests, $want_skipped skipped on V2, the rest passed"
