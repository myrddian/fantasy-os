# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Loop-head alignment across objects, sourced by run.sh. The compiler word-aligns each hot loop's
# head within its object's .text (compiler/image_layout.c), so ld must start each object's .text
# at a word (spec/abi/elf-v1.md#merged-objects). odd.o's .text is one RET, two bytes; hot.o,
# linked after it, keeps its loop head at a word address.

run_align_tests() {
    printf 'void odd(void)\n{\n}\n' > "$scratch/odd.c"
    printf 'int hot(int n)\n{\n    int s = 1;\n    int i;\n\n    for (i = 0; i < n; i++) {\n        s = s * 3 + i;\n    }\n    return s;\n}\n' \
        > "$scratch/hot.c"
    if ! "$cc" --ssa "$scratch/odd.c" -o "$scratch/odd.o" 2> "$scratch/err" ||
        ! "$cc" --ssa "$scratch/hot.c" -o "$scratch/hot.o" 2>> "$scratch/err" ||
        ! "$ld" --library -o "$scratch/oddhot.o" "$scratch/odd.o" "$scratch/hot.o" 2>> "$scratch/err"; then
        fail "align" "cannot build the objects: $(head -n 1 "$scratch/err")"
        return
    fi
    symbols_of "$scratch/oddhot.o"
    hot=$(awk '$5 == "hot" { print $4 }' "$scratch/syms")
    heads=$("$symbols" --loops "$scratch/oddhot.o" | sed -n 's/^loop //p')
    if [ "$hot" != 4 ]; then
        fail "align" "hot.o's .text starts at $hot, not the word after odd.o's two bytes"
    elif [ -z "$heads" ]; then
        fail "align" "no loop head found in the merged .text"
    else
        for head in $heads; do
            if [ $((0x$head % 4)) -ne 0 ]; then
                fail "align" "the loop head at $head is not word-aligned"
                return
            fi
        done
        pass
    fi
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
