#!/bin/sh
# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Usage: tools_fsck.sh MCP KERNEL.c32n DISK-TOOL SYSTEM-IMG
# FSCK (system/tools/fsck.HC, ADR 0015) and the DiskRead call it reads the disk with, run from the
# shell on the real kernel through MCP. The system disk has no problem. A scratch copy gets files
# in /F from cons32-disk, then the host damages it with byte edits at offsets it finds by walking
# the image itself (spec/disk/fat-v3.md), one damage of each kind FSCK checks for, chosen so that
# no damage causes another: FSCK must report each one once, in its walk order, and exit 1.
set -eu

mcp=$1
kernel=$2
disk_tool=$3
system_img=$4
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
trap 'exit 1' HUP INT TERM

INIT='{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"tools-fsck-test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}'
STEP_CLOCKS=10000000 # a usage error
FSCK_CLOCKS=50000000 # loading FSCK and checking the disk, which takes about 25,000,000

# shellcheck source=tests/integration/kernel/session.sh
. "$(dirname "$0")/session.sh"

img=$scratch/damaged.img
# The layout, from the system disk's boot block: the table's byte offset, the root's sectors and the
# last data cluster.
read -r table_start ROOT_START _ total LAST <<EOF
$(sh "$(dirname "$0")/../disk_geometry.sh" "$system_img")
EOF
TABLE=$((table_start * 512))
ROOT_SECTORS=32
CHAIN_END=$((0xFFFF))

# u16 OFFSET and u32 OFFSET: the little-endian number at a byte offset of the image.
u16() {
    od -An -tu2 -j "$1" -N 2 "$img" | tr -d ' '
}
u32() {
    od -An -tu4 -j "$1" -N 4 "$img" | tr -d ' '
}

# put OFFSET BYTE...: writes the bytes, given in decimal, at a byte offset of the image.
put() {
    put_at=$1
    shift
    put_bytes=
    for b in "$@"; do
        put_bytes=$put_bytes$(printf '\\%03o' "$b")
    done
    # shellcheck disable=SC2059
    printf "$put_bytes" | dd of="$img" bs=1 seek="$put_at" conv=notrunc 2>/dev/null
}
put_u16() {
    put "$1" $(($2 & 255)) $(($2 >> 8 & 255))
}
put_u32() {
    put "$1" $(($2 & 255)) $(($2 >> 8 & 255)) $(($2 >> 16 & 255)) $(($2 >> 24 & 255))
}

# in_sector SECTOR NAME: the byte offset of the live entry named NAME in a directory sector.
in_sector() {
    od -An -v -tu1 -j $(($1 * 512)) -N 512 "$img" | awk -v base=$(($1 * 512)) -v want="$2" '
        { for (i = 1; i <= NF; i++) b[n++] = $i }
        END {
            for (e = 0; e < 8; e++) {
                name = ""
                for (i = 0; i < 40 && b[64 * e + i] != 0; i++) name = name sprintf("%c", b[64 * e + i])
                if (name == want) { print base + 64 * e; exit }
            }
        }'
}

# entry_in DIR NAME: the byte offset of NAME's entry in the root (DIR 0) or in the subdirectory
# whose chain starts at cluster DIR.
entry_in() {
    if [ "$1" -eq 0 ]; then
        s=$ROOT_START
        while [ "$s" -lt $((ROOT_START + ROOT_SECTORS)) ]; do
            found=$(in_sector "$s" "$2")
            [ -z "$found" ] || { echo "$found"; return; }
            s=$((s + 1))
        done
    else
        c=$1
        while [ "$c" -ne "$CHAIN_END" ]; do
            found=$(in_sector "$c" "$2")
            [ -z "$found" ] || { echo "$found"; return; }
            c=$(u16 $((TABLE + 2 * c)))
        done
    fi
    fail "no entry $2 in directory $1"
}

# The files of the damage: 10 bytes take one cluster and 600 bytes two.
printf 'ten bytes\n' >"$scratch/ten"
head -c 600 /dev/zero | tr '\000' 'x' >"$scratch/six"
cp "$system_img" "$img"
"$disk_tool" "$img" mkdir /F
for name in ONE.TXT A.TXT B.TXT NEW.TXT DUP DUQ BADNAME TOP.TXT; do
    "$disk_tool" "$img" put "$scratch/ten" "/F/$name"
done
"$disk_tool" "$img" put "$scratch/six" /F/LONG.TXT
f=$(u32 $(($(entry_in 0 F) + 48)))

# A bad chain: ONE.TXT's one cluster leads to cluster 5, in the reserved sectors.
one=$(u32 $(($(entry_in "$f" ONE.TXT) + 48)))
put_u16 $((TABLE + 2 * one)) 5
# A bad chain at the top of the disk: TOP.TXT's one cluster leads just past the last data cluster.
put_u16 $((TABLE + 2 * $(u32 $(($(entry_in "$f" TOP.TXT) + 48))))) $((LAST + 1))
# A size mismatch: LONG.TXT keeps its two clusters but says 10 bytes, which need one.
put_u32 $(($(entry_in "$f" LONG.TXT) + 52)) 10
# A cross-link: B.TXT starts at A.TXT's cluster, and its own cluster is freed, so nothing is lost.
a=$(u32 $(($(entry_in "$f" A.TXT) + 48)))
b_entry=$(entry_in "$f" B.TXT)
put_u16 $((TABLE + 2 * $(u32 $((b_entry + 48))))) 0
put_u32 $((b_entry + 48)) "$a"
# A lost cluster: the disk's last cluster, free on the system disk, is marked as a chain's end.
[ "$(u16 $((TABLE + 2 * LAST)))" -eq 0 ] || fail "cluster $LAST is in use on the system disk"
put_u16 $((TABLE + 2 * LAST)) "$CHAIN_END"
# A stamp ahead: NEW.TXT's stamp is 5 above the counter.
put_u32 $(($(entry_in "$f" NEW.TXT) + 44)) $(($(u32 32) + 5))
# A duplicate name: DUQ becomes DUp, which equals DUP under case folding.
put $(($(entry_in "$f" DUQ) + 2)) 112
# A bad name: BADNAME's fourth byte becomes 7F, which FSCK shows as ?.
put $(($(entry_in "$f" BADNAME) + 3)) 127

start clean
cmd 'run FSCK' "$FSCK_CLOCKS"
cmd 'run FSCK -x'
cmd 'run FSCK /'
cmd 'run FSCK --' "$FSCK_CLOCKS"
finish

expect_lines 1 '/> run FSCK' '/>' "fsck: 0 problems" "exit 0"
expect_lines 2 '/> run FSCK -x' '/>' "usage: fsck" "exit 1"
expect_lines 3 '/> run FSCK /' '/>' "usage: fsck" "exit 1"
expect_lines 4 '/> run FSCK --' '/>' "fsck: 0 problems" "exit 0"

start damaged
cmd 'run FSCK' "$FSCK_CLOCKS"
finish "$img"

expect_lines 1 '/> run FSCK' '/>' \
    "/F/ONE.TXT: bad chain" \
    "/F/B.TXT: cross-linked" \
    "/F/NEW.TXT: stamp ahead" \
    "/F/DUp: duplicate name" \
    "/F/BAD?AME: bad name" \
    "/F/TOP.TXT: bad chain" \
    "/F/LONG.TXT: size mismatch" \
    "lost cluster $LAST" \
    "fsck: 8 problems" \
    "exit 1"

# A boot block that the medium cannot hold, its total one short or its root inside the table, is
# refused by the mount, which names the field. With no disk there is no shell, so FSCK, which reads
# the disk through the mounted kernel, never sees it.
refused() {
    cp "$system_img" "$img"
    put_u32 "$1" "$2"
    start "$3"
    screen
    finish "$img"
    jq -e -s --arg want "disk: not mounted, error -8: $4" '
        map(select(.id == 1001))[0].result.structuredContent.lines | index($want) != null
    ' "$out" >/dev/null || fail "$3: no '$4' in $(jq -s -c 'map(select(.id == 1001))[0].result.structuredContent.lines' "$out")"
}
refused 8 $((total - 1)) short "total sectors"
refused 20 $((ROOT_START - 1)) overlap "root start"

echo "tools_fsck: all tests passed"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
