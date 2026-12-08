# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Value model shape tests (docs/adr/0035-value-model.md), sourced by run.sh. Each C and HolyC32
# file in load_reuse/ is compiled to assembly on its own, by default and with --no-load-reuse, and each
# function its `// loads:` and `// seq:` lines name is checked in both. Load reuse belongs to the
# old path, so both compiles take --no-ssa.

# Prints the -S lines of function $1 in file $2, leading blanks removed and encoding widths
# dropped, up to the next function label.
function_body() {
    awk -v name="$1:" '
        $0 == name { inside = 1; next }
        inside && /^[A-Za-z_][A-Za-z0-9_]*:$/ && !/^__L/ { exit }
        inside { sub(/^[ \t]+/, ""); print }
    ' "$2" | sed -E 's/^([A-Z][A-Z0-9]*)\.(short|long) /\1 /'
}

count_loads() {
    function_body "$1" "$2" | grep -cE '^LOAD(B|BS|H|HS)?$' || true
}

# Exits 0 when the lines of SEQ (A | B | ...) are consecutive lines of the body in file $2.
body_has_sequence() {
    function_body "$1" "$3" | awk -v seq="$2" 'BEGIN { n = split(seq, want, / *\| */) }
        { line[NR] = $0 }
        END {
            for (i = 1; i + n - 1 <= NR; i++) {
                for (k = 1; k <= n && line[i + k - 1] == want[k]; k++) { }
                if (k > n) exit 0
            }
            exit 1
        }'
}

run_load_reuse_file() {
    name=load_reuse/$(basename "$1")
    if ! "$cc" -S --no-ssa "$1" -o "$scratch/reuse.s32" 2> "$scratch/err" ||
        ! "$cc" -S --no-ssa --no-load-reuse "$1" -o "$scratch/plain.s32" 2> "$scratch/err"; then
        fail "$name" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    directives loads "$1" > "$scratch/want"
    while read -r fn with without; do
        got=$(count_loads "$fn" "$scratch/reuse.s32")
        plain=$(count_loads "$fn" "$scratch/plain.s32")
        if [ "$got" = "$with" ] && [ "$plain" = "$without" ]; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "expected $with loads and $without without reuse, got $got and $plain"
        fi
    done < "$scratch/want"
    directives seq "$1" > "$scratch/want"
    while read -r fn seq; do
        if body_has_sequence "$fn" "$seq" "$scratch/reuse.s32"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "-S code lacks the sequence '$seq'"
        fi
    done < "$scratch/want"
}

run_load_reuse_tests() {
    for file in "$here"/load_reuse/*.c "$here"/load_reuse/*.HC; do
        [ -f "$file" ] && run_load_reuse_file "$file"
    done
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
