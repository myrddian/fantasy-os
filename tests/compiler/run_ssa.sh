# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# SSA lifting shape tests (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2),
# sourced by run.sh. Each file in ssa_shapes/ is compiled to assembly with --ssa-dump and with
# --ssa-report. Each `// ssa-has: FUNC TEXT` line needs TEXT in the dump of FUNC, each
# `// ssa-not: FUNC TEXT` line needs it absent, and each `// ssa-refused: FUNC REASON` line needs
# the report line `ssa: FUNC refused REASON`. Each `// ssa-asm: FUNC TEXT` line needs TEXT in the
# --ssa -S code of FUNC, encoding widths aside, and each `// ssa-asm-not: FUNC TEXT` line needs it
# absent, with or without them. Each `// ssa-asm-count: FUNC N TEXT` line needs exactly N lines
# with TEXT in that code. Each `// ssa-same: FUNC` line needs the --ssa code of FUNC to be
# its --no-ssa code, label numbers and addresses aside: a function that stays on the old path.
# No PICK, PUT or XCH of the --ssa code may reach past depth 62.
# Each `// ssa-count: FUNC N TEXT` line needs exactly N lines with TEXT in the dump of FUNC, and
# each `// ssa-report: FUNC TEXT` line a --ssa-report line of FUNC that ends with TEXT. The dump
# of FUNC.opt is FUNC after the step 3 passes. Under --ssa no function may fall back from step 4
# to the old path (ssa: FUNC step4 no-enter, leave, far or check). The dump and the report leave
# the assembly as it is without them, and --ssa must give other code than --no-ssa.
# run_other_backend repeats every program of programs/ with the other backend (run_programs.sh): the same
# result, balanced stacks and screen, and -S output that cons32-native reassembles to the same
# image byte for byte.

# Prints the --ssa-dump lines of function $1 in file $2, from its `function` line to the next.
ssa_section() {
    awk -v name="$1" '
        /^function / { inside = ($2 == name) }
        inside { print }
    ' "$2"
}

# Prints the -S code of function $1 in file $2, from its label to the next one not named __L,
# with the encoding widths.
ssa_asm_raw() {
    awk -v name="$1:" '
        /^[A-Za-z_.$][A-Za-z0-9_.$]*:$/ && !/^__L/ { inside = ($0 == name) }
        inside { print }
    ' "$2"
}

# The same without the encoding widths.
ssa_asm_section() {
    ssa_asm_raw "$1" "$2" | sed -E 's/^([[:space:]]+[A-Z][A-Z0-9]*)\.(short|long) /\1 /'
}

# Checks that the --ssa code in ssa.s32 reaches no stack word past the near depth 62 with PICK,
# PUT or XCH (docs/adr/0034-stack-resident-locals.md): the allocator must use the frame instead.
run_ssa_near() {
    far=$(awk '$1 ~ /^(PICK|PUT|XCH)(\.(short|long))?$/ && $2 ~ /^[0-9]+$/ && $2 + 0 > 62' \
        "$scratch/ssa.s32" | head -n 1)
    if [ -z "$far" ]; then
        passed=$((passed + 1))
    else
        fail "$name" "--ssa code reaches past depth 62: $far"
    fi
}

# The -S code of function $1 in file $2 with label numbers and hexadecimal addresses left out.
ssa_asm_plain() {
    ssa_asm_raw "$1" "$2" | sed -E 's/__L[0-9]+/__L/g; s/0x[0-9A-F]+/0x/g'
}

# Checks the ssa-same: lines of file $1: the --ssa code in ssa.s32 against the --no-ssa code in
# old.s32.
run_ssa_same() {
    directives ssa-same "$1" > "$scratch/want"
    while read -r fn; do
        ssa_asm_plain "$fn" "$scratch/ssa.s32" > "$scratch/same.ssa"
        ssa_asm_plain "$fn" "$scratch/old.s32" > "$scratch/same.old"
        if [ -s "$scratch/same.ssa" ] && cmp -s "$scratch/same.ssa" "$scratch/same.old"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa code differs from --no-ssa code"
        fi
    done < "$scratch/want"
}

# Checks the ssa-asm-count: lines of file $1 against the --ssa code in ssa.s32.
run_ssa_asm_counts() {
    directives ssa-asm-count "$1" > "$scratch/want"
    while read -r fn count text; do
        got=$(ssa_asm_section "$fn" "$scratch/ssa.s32" | grep -Fc -- "$text")
        if [ "$got" -eq "$count" ]; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa code has $got lines with '$text', not $count"
        fi
    done < "$scratch/want"
}

# Checks the ssa-asm: and ssa-asm-not: lines of file $1 against the --ssa code in ssa.s32.
run_ssa_asm() {
    directives ssa-asm "$1" > "$scratch/want"
    while read -r fn text; do
        if ssa_asm_section "$fn" "$scratch/ssa.s32" | grep -Fq -- "$text"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa code lacks '$text'"
        fi
    done < "$scratch/want"
    directives ssa-asm-not "$1" > "$scratch/want"
    while read -r fn text; do
        if ! ssa_asm_section "$fn" "$scratch/ssa.s32" | grep -q .; then
            fail "$name $fn" "--ssa code has no $fn"
        elif ssa_asm_section "$fn" "$scratch/ssa.s32" | grep -Fq -- "$text" ||
            ssa_asm_raw "$fn" "$scratch/ssa.s32" | grep -Fq -- "$text"; then
            fail "$name $fn" "--ssa code has '$text'"
        else
            passed=$((passed + 1))
        fi
    done < "$scratch/want"
}

# Checks the ssa-count: lines of file $1 against ssa.txt and its ssa-report: lines against
# report.txt.
run_ssa_counts() {
    directives ssa-count "$1" > "$scratch/want"
    while read -r fn count text; do
        got=$(ssa_section "$fn" "$scratch/ssa.txt" | grep -Fc -- "$text")
        if [ "$got" -eq "$count" ]; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa-dump has $got lines with '$text', not $count"
        fi
    done < "$scratch/want"
    directives ssa-report "$1" > "$scratch/want"
    while read -r fn text; do
        if awk -v head="ssa: $fn " -v tail="$text" '
            index($0, head) == 1 && length($0) >= length(tail) &&
                substr($0, length($0) - length(tail) + 1) == tail { found = 1 }
            END { exit !found }' "$scratch/report.txt"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa-report has no line of $fn ending '$text'"
        fi
    done < "$scratch/want"
}

# Checks that step 4 lowers every function of file $1 that it allocates: under --ssa, the report
# names none that ssa_lower sent back to the old path (no ENTER, a LEAVE, a far access or a failed
# check).
run_ssa_step4() {
    if ! "$cc" -S --ssa --ssa-report "$1" -o "$scratch/step4.s32" 2> "$scratch/step4.txt"; then
        fail "$name" "--ssa --ssa-report compile failed"
    elif ! grep -q '^ssa: step4 lowered ' "$scratch/step4.txt"; then
        fail "$name" "--ssa-report printed no step 4 totals"
    elif grep -Eq 'step4 (no-enter|leave|far|check)$' "$scratch/step4.txt"; then
        fail "$name" "step 4 fell back: $(grep -E 'step4 (no-enter|leave|far|check)$' "$scratch/step4.txt" | head -n 1)"
    else
        passed=$((passed + 1))
    fi
}

run_ssa_file() {
    name=ssa_shapes/$(basename "$1")
    if ! "$cc" -S "$1" -o "$scratch/plain.s32" 2> "$scratch/err" ||
        ! "$cc" -S --ssa-dump "$1" -o "$scratch/dump.s32" 2> "$scratch/ssa.txt" ||
        ! "$cc" -S --ssa-report "$1" -o "$scratch/report.s32" 2> "$scratch/report.txt"; then
        fail "$name" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if cmp -s "$scratch/plain.s32" "$scratch/dump.s32" && cmp -s "$scratch/plain.s32" "$scratch/report.s32"; then
        passed=$((passed + 1))
    else
        fail "$name" "--ssa-dump or --ssa-report changed the assembly"
    fi
    if ! "$cc" -S --ssa --no-ssa-guard "$1" -o "$scratch/ssa.s32" 2> "$scratch/err" ||
        ! "$cc" -S --no-ssa "$1" -o "$scratch/old.s32" 2> "$scratch/err"; then
        fail "$name" "--ssa or --no-ssa compile failed: $(head -n 1 "$scratch/err")"
    elif cmp -s "$scratch/ssa.s32" "$scratch/old.s32"; then
        fail "$name" "--ssa gives the code of --no-ssa"
    else
        passed=$((passed + 1))
        run_ssa_asm "$1"
        run_ssa_asm_counts "$1"
        run_ssa_same "$1"
        run_ssa_near
        run_ssa_step4 "$1"
    fi
    if grep -q '^ssa: lifted [0-9]* refused [0-9]* (' "$scratch/report.txt"; then
        passed=$((passed + 1))
    else
        fail "$name" "--ssa-report printed no totals"
    fi
    directives ssa-has "$1" > "$scratch/want"
    while read -r fn text; do
        if ssa_section "$fn" "$scratch/ssa.txt" | grep -Fq -- "$text"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa-dump lacks '$text'"
        fi
    done < "$scratch/want"
    directives ssa-not "$1" > "$scratch/want"
    while read -r fn text; do
        if ! ssa_section "$fn" "$scratch/ssa.txt" | grep -q '^block '; then
            fail "$name $fn" "--ssa-dump has no lifted $fn"
        elif ssa_section "$fn" "$scratch/ssa.txt" | grep -Fq -- "$text"; then
            fail "$name $fn" "--ssa-dump has '$text'"
        else
            passed=$((passed + 1))
        fi
    done < "$scratch/want"
    run_ssa_counts "$1"
    directives ssa-refused "$1" > "$scratch/want"
    while read -r fn reason; do
        if grep -Fqx -- "ssa: $fn refused $reason" "$scratch/report.txt"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa-report lacks 'ssa: $fn refused $reason'"
        fi
    done < "$scratch/want"
}

run_other_backend() {
    if [ "$default_ssa" -eq 1 ]; then
        program_extra=--no-ssa
    else
        program_extra=--ssa
    fi
    program_tag=" $program_extra"
    for file in "$here"/programs/*.c "$here"/programs/*.HC; do
        [ -f "$file" ] && run_program "$file"
    done
    program_extra=
    program_tag=
}

# Compare each selected instruction stream after removing address, encoding-width and
# layout padding differences. All three programs also execute the retry and check the copy.
run_ssa_guard() {
    for mode in normal plain guarded; do
        case "$mode" in
            normal) set -- --no-ssa ;;
            plain) set -- --ssa --no-ssa-guard ;;
            guarded) set -- --ssa ;;
        esac
        if ! "$cc" --compile-all "$@" -S --ssa-report "$here/options/ssa_guard.c" \
                -o "$scratch/$mode.s32" 2> "$scratch/$mode.report" ||
            ! "$native" asm "$scratch/$mode.s32" > "$scratch/guard.c32n" ||
            ! "$monitor" --native "$scratch/guard.c32n" --max-clocks 5000000 > "$scratch/guard.out" ||
            ! grep -q ' SP=00EFFFFC RP=01000000 .* TOS=0000002A$' "$scratch/guard.out"; then
            fail "SSA guard $mode" "copy or retry result, image, or stack pointers differ"
            return
        fi
        for fn in transfer answer; do
            ssa_asm_plain "$fn" "$scratch/$mode.s32" |
                sed -E '/^[[:space:]]+NOP$/d; s/\.(short|long) / /' > "$scratch/$fn-$mode"
        done
    done
    if grep -Fqx 'ssa: transfer step4 normal' "$scratch/guarded.report" &&
        cmp -s "$scratch/transfer-guarded" "$scratch/transfer-normal" &&
        ! cmp -s "$scratch/transfer-guarded" "$scratch/transfer-plain" &&
        cmp -s "$scratch/answer-guarded" "$scratch/answer-plain" &&
        ! cmp -s "$scratch/answer-guarded" "$scratch/answer-normal"; then
        passed=$((passed + 1))
    else
        fail "SSA guard" "selected code or report differs from the expected candidate"
    fi
}

run_ssa_tests() {
    run_ssa_guard
    for file in "$here"/ssa_shapes/*.c; do
        [ -f "$file" ] && run_ssa_file "$file"
    done
    run_other_backend
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
