#!/bin/sh
# Usage: fat.sh prepare|checkpoint TOOL SYSTEM-IMG IMAGE
#        fat.sh compare|compare-checkpoint TOOL SYSTEM-IMG IMAGE KERNEL-OUT
# The disk side of the test kernel's fat tests (kernel/test/fat_test.c, fat_v2_test.c,
# fat_full_test.c and fat_task_test.c). prepare makes the image the test kernel boots with: a
# copy of the system disk, whose /BIN/TST programs the load tests run, with /BIG.DAT taking all
# but 200 of the free clusters, so the full-disk test is short. compare builds the same image
# again, replays every change the fat tests make with cons32-disk, in the kernel's order, and
# checks the image the monitor saved (KERNEL-OUT) is byte-identical, stamps and the change counter
# included (spec/disk/fat-v2.md). The fill takes every free slot and cluster, which hides how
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

# The free clusters: table entries 97-16,383 that are 0.
free_clusters() {
    dd if="$image" bs=512 skip=1 count=64 2>/dev/null | od -An -v -tu2 |
        awk '{ for (i = 1; i <= NF; i++) { if (n >= 97 && $i == 0) f++; n++ } } END { print f + 0 }'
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

    "$tool" "$image" mkdir /SYS
    "$tool" "$image" mkdir /SYS/BIN
    "$tool" "$image" mkdir /SYS/BIN/DEEP
    write /SYS/BIN/DEEP/D.TXT 5 513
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

    write /SYS/BIN/REL.TXT 6 20
    "$tool" "$image" mkdir /SYS/BIN/NEW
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

    "$tool" "$image" rename /V2/Mixed.Case /SYS/BIN/moved.txt
    "$tool" "$image" rename /v2/ABCDEFGHIJ0123456789ABCDEFGHIJ0123456789 /V2/Short
    "$tool" "$image" rename /SYS/BIN/NEW /V2/Newer
    write /V2/Newer/Inside 18 3
}

# test_fat_trap changes nothing, test_fat_kill's write completes before its task ends and
# test_fat_corrupt restores what it damages, the exhausted counter included. Each later write
# reuses the slots and clusters an earlier delete freed, so the corruption test, whose order of
# effects the checkpoint pins, runs last before the fill.
replay_tasks() {
    write /K.DAT 13 30720
    "$tool" "$image" rm /K.DAT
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
        replay_tasks
        replay_full
        same "$5" ""
        ;;
    compare-checkpoint)
        prepare
        mark
        replay_files
        replay_v2
        replay_tasks
        same "$5" " before the fill"
        ;;
    *)
        fail "unknown mode $mode"
        ;;
esac
