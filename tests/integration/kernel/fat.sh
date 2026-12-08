#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: fat.sh prepare|checkpoint TOOL SYSTEM-IMG IMAGE
#        fat.sh compare|compare-checkpoint TOOL SYSTEM-IMG IMAGE KERNEL-OUT
# The disk side of the test kernel's fat tests (kernel/test/fat_test.c, fat_v2_test.c,
# fat_full_test.c and fat_task_test.c). prepare makes the image the test kernel boots with: a
# copy of the system disk, whose /BIN/TST programs the load tests run, with /BIG.DAT taking all
# but 200 of the free clusters, so the full-disk test is short. compare builds the same image
# again, replays every change the fat tests make with cons32-disk, in the kernel's order, and
# checks the image the monitor saved (KERNEL-OUT) is byte-identical, stamps and the change counter
# included (spec/disk/fat-v3.md). The fill takes every free slot and cluster, which hides how
# earlier calls left them, so the checkpoint modes mark the boot block's reserved bytes after the
# counter with CKPT, which makes the test kernel skip the fill, and compare the image as it was
# before it. The fat tests and this replay change together.
set -eu

mode=$1
tool=$2
system=$3
image=$4
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

LEFT_CLUSTERS=200 # free after /BIG.DAT

fail() {
    echo "fat: $*" >&2
    exit 1
}

prepare() {
    cp "$system" "$image"
    head -c $((($(free_clusters) - LEFT_CLUSTERS) * 512)) /dev/zero >"$work/big"
    "$tool" "$image" put "$work/big" /BIG.DAT
}

# pattern SEED N: byte i is 'A' + (SEED + i) % 26, as fat_pattern makes it.
pattern() {
    awk -v s="$1" -v n="$2" 'BEGIN { for (i = 0; i < n; i++) printf "%c", 65 + (s + i) % 26 }' \
        >"$work/data"
}

# write PATH SEED N and append PATH SEED N store pattern(SEED, N) as the kernel's calls do.
write() {
    pattern "$2" "$3"
    "$tool" "$image" write "$work/data" "$1"
}

append() {
    pattern "$2" "$3"
    "$tool" "$image" append "$work/data" "$1"
}

# The free clusters: the data clusters whose table entries are 0 (spec/disk/fat-v3.md), with the
# layout from the image's boot block.
free_clusters() {
    # shellcheck disable=SC2046
    set -- $(sh "$(dirname "$0")/../disk_geometry.sh" "$image")
    dd if="$image" bs=512 skip="$1" count=$((($4 + 255) / 256)) 2>/dev/null | od -An -v -tu2 |
        awk -v first="$3" -v last="$5" '
            { for (i = 1; i <= NF; i++) { if (n >= first && n <= last && $i == 0) f++; n++ } }
            END { print f + 0 }'
}

# test_fat_files, test_fat_dirs and test_fat_paths. Rejected calls change nothing, so they are
# not replayed.
replay_files() {
    write /A.TXT 0 700
    append /a.txt 1 900
    append /A.TXT 0 0
    append /E.TXT 0 0
    append /E.TXT 2 10
    write /A.TXT 3 300
    write /B.TXT 4 1100
    "$tool" "$image" rm /E.TXT
    write /Z.TXT 0 0

    "$tool" "$image" mkdir /USR
    "$tool" "$image" mkdir /USR/BIN
    "$tool" "$image" mkdir /USR/BIN/DEEP
    write /USR/BIN/DEEP/D.TXT 5 513
    "$tool" "$image" mkdir /MANY
    i=0
    while [ "$i" -lt 15 ]; do
        write "/MANY/F$i" "$i" 1
        i=$((i + 1))
    done
    "$tool" "$image" rm /MANY/F3
    write /MANY/G 20 5
    "$tool" "$image" mkdir /TMP
    "$tool" "$image" rm /TMP

    write /USR/BIN/REL.TXT 6 20
    "$tool" "$image" mkdir /USR/BIN/NEW
    write '/{}~^@-_.!#$' 7 3
}

# test_fat_names, test_fat_stat and test_fat_rename (fat_v2_test.c).
replay_v2() {
    "$tool" "$image" mkdir /V2
    write /V2/Abcdefghij0123456789Abcdefghij0123456789 14 40
    write /V2/Mixed.Case 15 600
    write /V2/MIXED.CASE 16 10

    append /V2/Mixed.Case 0 0
    "$tool" "$image" rm /Z.TXT
    write /V2/X 0 5
    "$tool" "$image" rm /V2/X
    append /V2/Mixed.Case 17 5

    "$tool" "$image" rename /V2/Mixed.Case /USR/BIN/moved.txt
    "$tool" "$image" rename /v2/ABCDEFGHIJ0123456789ABCDEFGHIJ0123456789 /V2/Short
    "$tool" "$image" rename /USR/BIN/NEW /V2/Newer
    write /V2/Newer/Inside 18 3
    "$tool" "$image" rename /A.TXT /a.txt
}

# deep BASE N prints BASE followed by /D1 ... /Dn-1, N names in all, as fat_v2_test.c's deep_path.
deep() {
    printf '%s' "$1"
    i=1
    while [ "$i" -lt "$2" ]; do
        printf '/D%d' "$i"
        i=$((i + 1))
    done
}

# test_fat_limits (fat_v2_test.c). The rejected renames change nothing.
replay_limits() {
    for base in /L /M; do
        n=1
        while [ "$n" -le 8 ]; do
            "$tool" "$image" mkdir "$(deep "$base" "$n")"
            n=$((n + 1))
        done
    done
    write "$(deep /L 8)/F" 19 1
    "$tool" "$image" rm "$(deep /L 8)/F"
    "$tool" "$image" rename /L "$(deep /M 8)/L"

    long=/P
    "$tool" "$image" mkdir "$long"
    for _ in 1 2 3 4 5 6; do
        long="$long/Abcdefghij0123456789Abcdefghij0123456789"
        "$tool" "$image" mkdir "$long"
    done
    write "$long/F23456" 20 1
    "$tool" "$image" rename /P /Q
}

# test_fat_trap changes nothing, test_fat_kill's write completes before its task ends,
# test_disk_free writes and deletes one file, and test_fat_corrupt restores what it damages, the
# exhausted counter included. Each later write
# reuses the slots and clusters an earlier delete freed, so the corruption test, whose order of
# effects the checkpoint pins, runs last before the fill.
replay_tasks() {
    write /K.DAT 13 30720
    "$tool" "$image" rm /K.DAT
    write /D.DAT 21 1500
    "$tool" "$image" rm /D.DAT
    "$tool" "$image" mkdir /CD
    "$tool" "$image" rm /CD
    write /C.TXT 8 1000
    "$tool" "$image" rm /C.TXT
}

# test_fat_full fills the disk.
replay_full() {
    size=$(($(free_clusters) * 512 - 100))
    write /FILL.DAT 10 "$size"
    write /EMPTY.TXT 0 0
    "$tool" "$image" rename /EMPTY.TXT /Empty2.txt
    append /FILL.DAT 12 100
    [ "$(free_clusters)" -eq 0 ] || fail "the replay did not fill the disk"
}

# The checkpoint mark: CKPT at byte 36 of the boot block, just after the change counter, which
# the tool and kernel preserve.
mark() {
    printf CKPT | dd of="$image" bs=1 seek=36 conv=notrunc 2>/dev/null
}

same() {
    cmp "$image" "$1" >"$work/cmp" 2>&1 ||
        fail "the kernel's image differs from cons32-disk's$2: $(cat "$work/cmp")"
}

case $mode in
    prepare)
        prepare
        ;;
    checkpoint)
        prepare
        mark
        ;;
    compare)
        prepare
        replay_files
        replay_v2
        replay_limits
        replay_tasks
        replay_full
        same "$5" ""
        ;;
    compare-checkpoint)
        prepare
        mark
        replay_files
        replay_v2
        replay_limits
        replay_tasks
        same "$5" " before the fill"
        ;;
    *)
        fail "unknown mode $mode"
        ;;
esac

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
