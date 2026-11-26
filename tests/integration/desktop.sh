#!/bin/sh
# Checks the desktop's --disk and --disk-out options with a dummy display.
# Usage: sh tests/integration/desktop.sh build/cons32-desktop build/cons32-disk build/disk-read.c32n \
#            build/devices-demo.c32n
set -eu

desktop=$1
disk_tool=$2
program=$3
writer=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "desktop.sh: $*" >&2
    exit 1
}

# expect_exit STATUS MESSAGE ARGUMENT...: the desktop exits with STATUS and its standard error has MESSAGE.
expect_exit() {
    want=$1
    text=$2
    shift 2
    status=0
    "$desktop" "$@" > "$scratch/stdout" 2> "$scratch/stderr" || status=$?
    [ "$status" = "$want" ] || fail "$*: status $status, expected $want"
    grep -F -- "$text" "$scratch/stderr" > /dev/null || fail "$*: no '$text' in $(cat "$scratch/stderr")"
}

"$disk_tool" "$scratch/source.img" format
"$desktop" --once --disk "$scratch/source.img" "$program" > "$scratch/stdout"
grep -F "Presented 640 x 480" "$scratch/stdout" > /dev/null || fail "the program did not finish"
[ ! -e "$scratch/out.img" ] || fail "an image was written without --disk-out"

# The program only reads, so the exported medium equals the loaded one.
"$desktop" --once --disk "$scratch/source.img" --disk-out "$scratch/out.img" "$program" > /dev/null
cmp "$scratch/source.img" "$scratch/out.img" || fail "exported medium differs"

# The devices demo writes sector 2, and --disk-out exports it on exit.
"$desktop" --once --disk "$scratch/source.img" --disk-out "$scratch/written.img" "$writer" > /dev/null
[ "$(wc -c < "$scratch/written.img" | tr -d ' ')" = 8388608 ] || fail "exported size"
[ "$(od -An -tx1 -j 1024 -N 4 "$scratch/written.img" | tr -d ' \n')" = 44332211 ] || fail "sector 2 not exported"
cmp "$scratch/source.img" "$scratch/written.img" > /dev/null && fail "the write left no trace"

head -c 100 /dev/zero > "$scratch/unaligned.img"
expect_exit 1 "absent.img" --once --disk "$scratch/absent.img" "$program"
expect_exit 1 "sector-aligned" --once --disk "$scratch/unaligned.img" "$program"
expect_exit 2 "Usage" --once --disk-out "$scratch/out.img" "$program"
expect_exit 2 "Usage" --once --disk "$scratch/source.img"
expect_exit 2 "Usage" --once --disk "$scratch/source.img" --disk "$scratch/source.img" "$program"
expect_exit 2 "Usage" --once "$program" "$program"
expect_exit 2 "Usage"

echo "desktop: ok"
