# SSA lifting shape tests (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2),
# sourced by run.sh. Each file in ssa_shapes/ is compiled to assembly with --ssa-dump, and each
# `// ssa-has: FUNC TEXT` line needs TEXT in the dump of FUNC. The dump and --ssa leave the
# assembly as it is without them.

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
        ! "$cc" -S --ssa "$1" -o "$scratch/ssa.s32" 2> "$scratch/err"; then
        fail "$name" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if cmp -s "$scratch/plain.s32" "$scratch/dump.s32" && cmp -s "$scratch/plain.s32" "$scratch/ssa.s32"; then
        passed=$((passed + 1))
    else
        fail "$name" "--ssa-dump or --ssa changed the assembly"
    fi
    directives ssa-has "$1" > "$scratch/want"
    while read -r fn text; do
        if ssa_section "$fn" "$scratch/ssa.txt" | grep -Fq -- "$text"; then
            passed=$((passed + 1))
        else
            fail "$name $fn" "--ssa-dump lacks '$text'"
        fi
    done < "$scratch/want"
}

run_ssa_tests() {
    for file in "$here"/ssa_shapes/*.c; do
        [ -f "$file" ] && run_ssa_file "$file"
    done
}
