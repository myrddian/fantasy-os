# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Malformed inputs, sourced by run.sh, which defines fail, pass and the variables used here.
# Each test patches the bytes of a real fixture object, and ld must exit 1, write nothing and
# print exactly the diagnostic that names the fault.

# Prints the little-endian field of SIZE bytes at OFFSET in FILE, in decimal: le FILE OFFSET SIZE.
le() {
    od -An -tu1 -j "$2" -N "$3" "$1" | awk '{ for (i = NF; i >= 1; i--) v = v * 256 + $i } END { print v }'
}

# Writes VALUE little-endian as SIZE bytes at OFFSET in FILE: patch FILE OFFSET VALUE SIZE.
patch() {
    value=$3
    bytes=""
    i=0
    while [ "$i" -lt "$4" ]; do
        bytes="$bytes$(printf '\\%03o' $((value % 256)))"
        value=$((value / 256))
        i=$((i + 1))
    done
    # shellcheck disable=SC2059
    printf "$bytes" | dd of="$1" bs=1 seek="$2" conv=notrunc 2> /dev/null
}

# Prints the field at byte FIELD of the header of section K in FILE: shdr FILE K FIELD.
shdr() {
    le "$1" $(($(le "$1" 32 4) + 40 * $2 + $3)) 4
}

# Prints the file offset of symbol INDEX of FILE.
sym_at() {
    printf '%s\n' $(($(shdr "$1" 4 16) + 16 * $2))
}

# Copies the fixture NAME.o to $scratch/bad-NAME.o and prints the copy's path.
fresh() {
    cp "$scratch/$1.o" "$scratch/bad-$1.o"
    printf '%s\n' "$scratch/bad-$1.o"
}

# expect_exact NAME LINE ARG...: ld --nostdlib ARG... must exit 1, write no $scratch/out.o and print
# exactly LINE on stderr.
expect_exact() {
    name=$1
    line=$2
    shift 2
    rm -f "$scratch/out.o"
    status=0
    "$ld" --nostdlib "$@" 2> "$scratch/err" || status=$?
    if [ "$status" -ne 1 ]; then
        fail "$name" "exit status $status, expected 1"
    elif [ -e "$scratch/out.o" ]; then
        fail "$name" "ld wrote an output file"
    elif [ "$(cat "$scratch/err")" != "$line" ]; then
        fail "$name" "expected exactly '$line', got '$(cat "$scratch/err")'"
    else
        pass
    fi
}

run_malformed_tests() {
    out="$scratch/out.o"
    "$symbols" "$scratch/main.o" > "$scratch/main.syms"
    local_sym=$(awk '$2 == "L" && $3 ~ /^[123]$/ && $1 >= 4 { print $1; exit }' "$scratch/main.syms")
    undef_sym=$(awk '$3 == "UND" { print $1; exit }' "$scratch/main.syms")
    if [ -z "$local_sym" ] || [ -z "$undef_sym" ] || [ "$(shdr "$scratch/main.o" 7 20)" -eq 0 ]; then
        fail "malformed" "main.o lacks a defined local, an import or a .text relocation"
        return
    fi

    bad=$(fresh main)
    patch "$bad" $(($(shdr "$bad" 7 16) + 4)) 255 1
    expect_exact "bad text relocation" "ld: $bad: bad or unordered packed relocation" -o "$out" "$bad"

    bad=$(fresh main)
    patch "$bad" $(($(sym_at "$bad" "$local_sym") + 4)) 2147483644 4
    expect_exact "symbol outside its section" "ld: $bad: symbol outside its section" -o "$out" "$bad"

    bad=$(fresh main)
    patch "$bad" $(($(sym_at "$bad" "$local_sym") + 14)) 0 2
    expect_exact "undefined local" "ld: $bad: an undefined local symbol" -o "$out" "$bad"

    bad=$(fresh main)
    patch "$bad" $(($(sym_at "$bad" "$undef_sym") + 14)) 65521 2
    expect_exact "absolute global" "ld: $bad: an absolute global symbol" -o "$out" "$bad"

    bad=$(fresh main)
    patch "$bad" "$(sym_at "$bad" "$undef_sym")" 0 4
    expect_exact "unnamed import" "ld: $bad: an undefined symbol without a name" -o "$out" "$bad"

    bad=$(fresh main)
    patch "$bad" $(($(shdr "$bad" 5 16) + $(shdr "$bad" 5 20) - 1)) 120 1
    expect_exact "strtab without NUL" "ld: $bad: .strtab does not end with NUL" -o "$out" "$bad"

    bad=$(fresh main)
    patch "$bad" $(($(le "$bad" 32 4) + 40 * 4 + 28)) $(($(shdr "$bad" 4 20) / 16 + 1)) 4
    expect_exact "bad sh_info" "ld: $bad: unexpected .symtab sh_info" -o "$out" "$bad"

    # Two .bss sections of C0000000 bytes do not fit in one merged .bss.
    big_pair=$(fresh pair)
    big_count=$(fresh count)
    patch "$big_pair" $(($(le "$big_pair" 32 4) + 40 * 3 + 20)) 3221225472 4
    patch "$big_count" $(($(le "$big_count" 32 4) + 40 * 3 + 20)) 3221225472 4
    expect_exact "bss overflow" "ld: $big_count: the merged .bss does not fit in 32 bits" \
        -o "$out" "$big_pair" "$big_count"
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
