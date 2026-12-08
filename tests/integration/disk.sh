#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Runs cons32-disk through the formatting, file, directory, rename, error and upgrade cases.
# Usage: sh tests/integration/disk.sh build/cons32-disk
set -eu

tool=$1
here=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

image="$scratch/disk.img"
fail() {
    echo "disk.sh: $*" >&2
    exit 1
}

# expect_status STATUS MESSAGE COMMAND...: the command exits with STATUS and its standard
# error contains MESSAGE.
expect_status() {
    want=$1
    text=$2
    shift 2
    status=0
    "$@" > "$scratch/stdout" 2> "$scratch/stderr" || status=$?
    [ "$status" = "$want" ] || fail "$*: status $status, expected $want"
    grep -F -- "$text" "$scratch/stderr" > /dev/null || fail "$*: no '$text' in $(cat "$scratch/stderr")"
}

# expect_unchanged MESSAGE COMMAND...: the command fails with status 1 and the image keeps its bytes.
expect_unchanged() {
    text=$1
    shift
    cp "$image" "$scratch/before.img"
    expect_status 1 "$text" "$@"
    cmp "$image" "$scratch/before.img" || fail "$*: changed the image"
}

# put_u32 FILE OFFSET VALUE writes a little-endian word into FILE.
put_u32() {
    printf "$(printf '\\%03o\\%03o\\%03o\\%03o' $(($3 & 255)) $(($3 >> 8 & 255)) $(($3 >> 16 & 255)) \
        $(($3 >> 24 & 255)))" | dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null
}

# make_file NAME SIZE writes SIZE bytes of a repeating pattern.
make_file() {
    awk -v n="$2" 'BEGIN { for (i = 0; i < n; i++) printf "%c", 65 + (i % 26) }' > "$scratch/$1"
}

"$tool" "$image" format
# shellcheck disable=SC2046
set -- $(sh "$here/disk_geometry.sh" "$image")
total=$4
image_bytes=$((total * 512))
[ "$(wc -c < "$image" | tr -d ' ')" = "$image_bytes" ] || fail "the image is not its total sectors"
[ "$(head -c 8 "$image" | od -An -tx1 | tr -d ' \n')" = 4333324603000000 ] || fail "boot block header"
# format writes the same image as before its geometry became data (ADR 0023, amendment).
[ "$(cksum < "$image" | cut -d ' ' -f 1)" = 532385149 ] || fail "format's image changed"
[ -z "$("$tool" "$image" ls /)" ] || fail "root is not empty"

# A boot block is checked against the medium: a total one short of it, and a root that overlaps
# the table, are refused, naming the field.
cp "$image" "$scratch/short.img"
put_u32 "$scratch/short.img" 8 $((total - 1))
expect_status 1 "total sectors" "$tool" "$scratch/short.img" ls /
cp "$image" "$scratch/overlap.img"
put_u32 "$scratch/overlap.img" 20 $(($1 + $(od -An -tu4 -j 16 -N 4 "$image") - 1))
expect_status 1 "root start" "$tool" "$scratch/overlap.img" ls /

for size in 0 1 512 513 100000; do
    make_file "in$size" "$size"
    "$tool" "$image" put "$scratch/in$size" "/F$size.TXT"
    "$tool" "$image" get "/F$size.TXT" "$scratch/out$size"
    cmp "$scratch/in$size" "$scratch/out$size" || fail "size $size differs"
done
"$tool" "$image" ls / > "$scratch/listing"
printf 'F0.TXT\t0\nF1.TXT\t1\nF512.TXT\t512\nF513.TXT\t513\nF100000.TXT\t100000\n' > "$scratch/expected"
cmp "$scratch/listing" "$scratch/expected" || fail "root listing"

"$tool" "$image" mkdir /SYS
"$tool" "$image" mkdir /sys/bin
"$tool" "$image" put "$scratch/in513" /SYS/BIN/data.bin
[ "$("$tool" "$image" ls /SYS)" = "bin/	<DIR>" ] || fail "sys listing"
[ "$("$tool" "$image" ls /SYS/BIN)" = "data.bin	513" ] || fail "bin listing"

expect_unchanged "name" "$tool" "$image" put "$scratch/in1" /AbcdefghijAbcdefghijAbcdefghijAbcdefghijX
expect_unchanged "not found" "$tool" "$image" put "$scratch/in1" /MISSING/X.TXT
expect_unchanged "not found" "$tool" "$image" mkdir /MISSING/D
expect_unchanged "not empty" "$tool" "$image" rm /SYS
expect_unchanged "exists" "$tool" "$image" mkdir /SYS
expect_unchanged "exists" "$tool" "$image" put "$scratch/in1" /F1.TXT
expect_unchanged "not found" "$tool" "$image" rm /NOPE
head -c 33500000 /dev/zero > "$scratch/huge"
expect_unchanged "space" "$tool" "$image" put "$scratch/huge" /HUGE.BIN

before_rm=$(cksum < "$image")
"$tool" "$image" rm /F100000.TXT
[ "$(cksum < "$image")" != "$before_rm" ] || fail "rm changed nothing"
"$tool" "$image" put "$scratch/in100000" /F100000.TXT
"$tool" "$image" get /F100000.TXT "$scratch/again"
cmp "$scratch/in100000" "$scratch/again" || fail "refill differs"

"$tool" "$image" rm /SYS/BIN/DATA.BIN
"$tool" "$image" rm /SYS/BIN
"$tool" "$image" rm /SYS
[ "$("$tool" "$image" ls / | grep -c '<DIR>')" = 0 ] || fail "directories remain"

# write replaces a file, append extends it, and a full disk refuses both without a change.
make_file big 3000
make_file mid 1700
head -c 1000 "$scratch/big" > "$scratch/head"
tail -c 2000 "$scratch/big" > "$scratch/tail"
"$tool" "$image" put "$scratch/head" /GROW.TXT
"$tool" "$image" append "$scratch/tail" /GROW.TXT
"$tool" "$image" get /GROW.TXT "$scratch/grown"
cmp "$scratch/big" "$scratch/grown" || fail "append differs"
"$tool" "$image" write "$scratch/mid" /GROW.TXT
"$tool" "$image" get /GROW.TXT "$scratch/grown"
cmp "$scratch/mid" "$scratch/grown" || fail "write differs"
"$tool" "$image" write "$scratch/mid" /MADE.TXT
"$tool" "$image" append "$scratch/mid" /APPENDED.TXT
"$tool" "$image" get /APPENDED.TXT "$scratch/grown"
cmp "$scratch/mid" "$scratch/grown" || fail "append to a missing file differs"
[ "$("$tool" "$image" ls / | grep -c 'GROW.TXT	1700')" = 1 ] || fail "write size"
"$tool" "$image" mkdir /DIR
expect_unchanged "is a directory" "$tool" "$image" write "$scratch/mid" /DIR
expect_unchanged "is a directory" "$tool" "$image" append "$scratch/mid" /DIR
expect_unchanged "space" "$tool" "$image" write "$scratch/huge" /GROW.TXT
expect_unchanged "space" "$tool" "$image" append "$scratch/huge" /GROW.TXT
expect_status 2 "Usage" "$tool" "$image" write "$scratch/mid"
expect_status 2 "Usage" "$tool" "$image" append "$scratch/mid"

expect_status 2 "Usage" "$tool"
expect_status 2 "Usage" "$tool" "$image" frobnicate
expect_status 2 "Usage" "$tool" "$image" ls
expect_status 1 "must be $image_bytes bytes (32 MiB)" "$tool" "$scratch/in513" ls /
expect_status 1 "absent.img" "$tool" "$scratch/absent.img" ls /

# The FAT v2 features that v3 keeps: a 40-byte name, stamps in order, rename, a failure that leaves the counter alone.
v2="$scratch/v2.img"
"$tool" "$v2" format
counter() {
    dd if="$1" bs=1 skip=32 count=4 2>/dev/null | od -An -tx1 | tr -d ' \n'
}
[ "$(counter "$v2")" = 00000000 ] || fail "v2 counter"
name40=AbcdefghijAbcdefghijAbcdefghijAbcdefghij
"$tool" "$v2" mkdir /Include
"$tool" "$v2" put "$scratch/in513" "/include/$name40"
"$tool" "$v2" get "/INCLUDE/$(echo "$name40" | tr a-z A-Z)" "$scratch/v2out"
cmp "$scratch/in513" "$scratch/v2out" || fail "v2 mixed-case lookup"
"$tool" "$v2" write "$scratch/in1" /Second
"$tool" "$v2" ls -l /Include > "$scratch/listing"
printf '%s\t513\t2\n' "$name40" > "$scratch/expected"
cmp "$scratch/listing" "$scratch/expected" || fail "v2 ls -l"
"$tool" "$v2" rename /second /Include/Third
"$tool" "$v2" ls -l /Include > "$scratch/listing"
printf '%s\t513\t2\nThird\t1\t4\n' "$name40" > "$scratch/expected"
cmp "$scratch/listing" "$scratch/expected" || fail "rename listing"
[ "$(counter "$v2")" = 04000000 ] || fail "v2 counter after 4"
image="$v2"
expect_unchanged "name" "$tool" "$v2" put "$scratch/in1" "/${name40}x"
expect_unchanged "not found" "$tool" "$v2" mkdir /MISSING/D
expect_unchanged "space" "$tool" "$v2" put "$scratch/huge" /HUGE.BIN
expect_unchanged "exists" "$tool" "$v2" rename /Include/Third "/include/$name40"
expect_unchanged "into itself" "$tool" "$v2" rename /Include /Include/Inner
expect_status 2 "Usage" "$tool" "$v2" rename /Include

# upgrade: an 8 MiB v1 image, made by hand since the tool no longer writes v1, with the geometry
# that the formula gives 8 MiB (spec/disk/fat-v1.md) and one root entry, TOP.TXT, whose one byte
# lies in the first data cluster.
v1="$scratch/v1.img"
v1_total=$((8388608 / 512))
v1_table=$(((2 * v1_total + 511) / 512))
v1_root=$((1 + v1_table))
v1_data=$((v1_root + 32))
head -c 8388608 /dev/zero > "$v1"
printf 'C32F' | dd of="$v1" bs=1 conv=notrunc 2>/dev/null
for word in 1 "$v1_total" 1 "$v1_table" "$v1_root" 32 "$v1_data"; do
    put_u32 "$v1" $((4 + 4 * ${field:=0})) "$word"
    field=$((field + 1))
done
# The table entries below the data clusters are reserved, FFFE.
awk -v n="$v1_data" 'BEGIN { for (i = 0; i < n; i++) printf "\376\377" }' |
    dd of="$v1" bs=1 seek=512 conv=notrunc 2>/dev/null
printf 'TOP     TXT' | dd of="$v1" bs=1 seek=$((v1_root * 512)) conv=notrunc 2>/dev/null
put_u32 "$v1" $((v1_root * 512 + 26)) $((v1_data | 1 << 16))
printf '\377\377' | dd of="$v1" bs=1 seek=$((512 + 2 * v1_data)) conv=notrunc 2>/dev/null
printf 'Z' | dd of="$v1" bs=1 seek=$((v1_data * 512)) conv=notrunc 2>/dev/null
image="$v1"
expect_unchanged "upgrade" "$tool" "$v1" ls /
expect_unchanged "upgrade" "$tool" "$v1" put "$scratch/in1" /NEW.TXT
"$tool" "$v1" upgrade
[ "$(wc -c < "$v1" | tr -d ' ')" = "$image_bytes" ] || fail "the upgraded image is not 32 MiB"
"$tool" "$v1" ls -l / > "$scratch/listing"
printf 'TOP.TXT\t1\t1\n' > "$scratch/expected"
cmp "$scratch/listing" "$scratch/expected" || fail "upgrade listing"
"$tool" "$v1" get /top.txt "$scratch/again"
[ "$(cat "$scratch/again")" = Z ] || fail "upgrade content"
expect_unchanged "already" "$tool" "$v1" upgrade
[ "$(wc -c < "$v1" | tr -d ' ')" = "$image_bytes" ] || fail "the upgraded image is not 32 MiB"

echo "disk: ok"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
