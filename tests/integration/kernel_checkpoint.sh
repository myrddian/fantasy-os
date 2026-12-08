#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: kernel_checkpoint.sh MONITOR KERNEL-TEST.c32n DISK-TOOL SYSTEM-IMG
# The test kernel's checkpoint run, split from kernel.sh so that each stays under 60 seconds. The
# image is the system disk marked by kernel/fat.sh so that the test kernel skips the full-disk fill,
# and fat.sh checks the image the run leaves against the replay of the fat tests before the fill.
# The clock cap is a run-length budget, the same as kernel.sh's: the run takes about 785,000,000.
set -eu

monitor=$1
test_kernel=$2
disk_tool=$3
system_img=$4
here=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "kernel checkpoint: $*" >&2
    exit 1
}

sh "$here/kernel/fat.sh" checkpoint "$disk_tool" "$system_img" "$scratch/disk.img"
"$monitor" --native "$test_kernel" --max-clocks 1200000000 --text "$scratch/screen.txt" \
    --disk "$scratch/disk.img" --disk-out "$scratch/disk-out.img" >"$scratch/run.out" 2>&1 ||
    fail "checkpoint run failed: $(cat "$scratch/run.out")"
grep -q ' TOS=0000600D$' "$scratch/run.out" || fail "checkpoint run did not pass: $(cat "$scratch/screen.txt")"
sh "$here/kernel/fat.sh" compare-checkpoint "$disk_tool" "$system_img" "$scratch/expected.img" \
    "$scratch/disk-out.img"
echo "kernel checkpoint: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
