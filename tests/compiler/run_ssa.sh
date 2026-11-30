# SSA lifting shape tests (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2),
# sourced by run.sh. Each file in ssa_shapes/ is compiled to assembly with --ssa-dump and with
# --ssa-report. Each `// ssa-has: FUNC TEXT` line needs TEXT in the dump of FUNC, each
# `// ssa-not: FUNC TEXT` line needs it absent, and each `// ssa-refused: FUNC REASON` line needs
# the report line `ssa: FUNC refused REASON`. The dump and the report leave the assembly as it is
# without them, and --ssa must give other code than --no-ssa. run_ssa_programs repeats every program of programs/ with --ssa (run_programs.sh):
# the same result, balanced stacks and screen, and -S output that cons32-native reassembles to
# the same image byte for byte.

# Prints the --ssa-dump lines of function $1 in file $2, from its `function` line to the next.
ssa_section() {
    awk -v name="$1" '
        /^function / { inside = ($2 == name) }
        inside { print }
    ' "$2"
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
    if ! "$cc" -S --ssa "$1" -o "$scratch/ssa.s32" 2> "$scratch/err" ||
        ! "$cc" -S --no-ssa "$1" -o "$scratch/old.s32" 2> "$scratch/err"; then
        fail "$name" "--ssa or --no-ssa compile failed: $(head -n 1 "$scratch/err")"
    elif cmp -s "$scratch/ssa.s32" "$scratch/old.s32"; then
        fail "$name" "--ssa gives the code of --no-ssa"
    else
        passed=$((passed + 1))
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
    directives ssa-refused "$1" > "$scratch/want"
    while read -r fn reason; do
        if grep -Fqx -- "ssa: $fn refused $reason" "$scratch/report.txt"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa-report lacks 'ssa: $fn refused $reason'"
        fi
    done < "$scratch/want"
}

run_ssa_programs() {
    program_extra=--ssa
    program_tag=" --ssa"
    for file in "$here"/programs/*.c "$here"/programs/*.HC; do
        [ -f "$file" ] && run_program "$file"
    done
    program_extra=
    program_tag=
}

run_ssa_tests() {
    for file in "$here"/ssa_shapes/*.c; do
        [ -f "$file" ] && run_ssa_file "$file"
    done
    run_ssa_programs
}
