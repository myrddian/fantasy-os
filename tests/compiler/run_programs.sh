# Program runner of the compiler test harness, sourced by run.sh, which documents the
# programs/ directives and defines fail, directives, with_files and the variables used here.
# A repeat run sets program_extra to further compiler options and program_tag to the suffix of
# its test names; it checks the result, the stacks, the screen and the -S round trip, but not
# the shape directives (asm:, asm-not:, asm-seq:), which pin the default path's code.
program_extra=
program_tag=

# 1 when the compiler's default is the SSA path (built with CONS32CC_SSA=1): ssa_shapes/vars.c,
# whose code --ssa changes, then compiles differently by default than with --no-ssa.
default_ssa=0
if "$cc" -S "$here/ssa_shapes/vars.c" -o "$scratch/default.s32" 2> /dev/null &&
    "$cc" -S --no-ssa "$here/ssa_shapes/vars.c" -o "$scratch/old.s32" 2> /dev/null &&
    ! cmp -s "$scratch/default.s32" "$scratch/old.s32"; then
    default_ssa=1
fi

check_screen() {
    directives screen "$1" > "$scratch/want"
    [ -s "$scratch/want" ] || return 0
    awk 'NR == FNR { want[++n] = $0; next }
         k < n && $0 == want[k + 1] { k++ }
         END { exit k != n }' "$scratch/want" "$scratch/screen.txt"
}

# Compiles FILE with -S, assembles the text and compares it with out.c32n.
check_assembly() {
    # shellcheck disable=SC2046
    if ! "$cc" --compile-all $(cat "$scratch/opts") -S -I "$include" -I "$kernel_include" "$1" $(cat "$scratch/with") \
        -o "$scratch/out.s32" 2> "$scratch/err"; then
        fail "$name" "-S failed: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! "$native" asm "$scratch/out.s32" > "$scratch/re.c32n" 2> "$scratch/err"; then
        fail "$name" "-S output does not assemble: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! cmp -s "$scratch/out.c32n" "$scratch/re.c32n"; then
        fail "$name" "-S output assembles to a different image"
        return 1
    fi
    if [ "$program_extra" = "--ssa" ]; then
        check_shapes "$1" "$scratch/out.s32" ssa-
        return $?
    fi
    [ -z "$program_tag" ] || return 0
    # The shape directives pin the old path's passes (stack locals, load reuse, peephole). When the
    # default is the old path they are checked on out.s32; when it is the SSA path, on a second
    # compile with --no-ssa.
    cp "$scratch/out.s32" "$scratch/old.s32"
    # shellcheck disable=SC2046
    if [ "$default_ssa" -eq 1 ] &&
        ! "$cc" --compile-all $(cat "$scratch/opts") --no-ssa -S -I "$include" -I "$kernel_include" "$1" \
            $(cat "$scratch/with") -o "$scratch/old.s32" 2> "$scratch/err"; then
        fail "$name" "-S --no-ssa failed: $(head -n 1 "$scratch/err")"
        return 1
    fi
    check_shapes "$1" "$scratch/old.s32" ""
}

# The same directives with an ssa- prefix pin the actual selected SSA path.
check_shapes() {
    # Shape checks ignore encoding width. The assembled bytes above still enforce it exactly.
    sed -E 's/^([[:space:]]+[A-Z][A-Z0-9]*)\.(short|long) /\1 /' "$2" > "$scratch/shape.s32"
    directives "${3}asm" "$1" > "$scratch/want"
    while IFS= read -r text; do
        if ! grep -Fq -- "$text" "$scratch/shape.s32"; then
            fail "$name" "-S output lacks '$text'"
            return 1
        fi
    done < "$scratch/want"
    directives "${3}asm-not" "$1" > "$scratch/want"
    while IFS= read -r text; do
        if grep -Fq -- "$text" "$scratch/shape.s32"; then
            fail "$name" "-S output unexpectedly contains '$text'"
            return 1
        fi
    done < "$scratch/want"
    check_sequences "$1" "$3"
}

# Exits 0 when the lines of SEQ (A | B | ...) appear as consecutive lines of out.s32.
has_sequence() {
    awk -v seq="$1" 'BEGIN { n = split(seq, want, / *\| */) }
         { sub(/^[ \t]+/, ""); line[NR] = $0 }
         END {
             for (i = 1; i + n - 1 <= NR; i++) {
                 for (k = 1; k <= n && line[i + k - 1] == want[k]; k++) { }
                 if (k > n) exit 0
             }
             exit 1
         }' "$scratch/shape.s32"
}

# Every `// asm-seq:` of FILE must appear as consecutive lines of out.s32, and no
# `// asm-seq-not:` may.
check_sequences() {
    directives "${2}asm-seq" "$1" > "$scratch/want"
    while IFS= read -r seq; do
        if ! has_sequence "$seq"; then
            fail "$name" "-S output lacks the sequence '$seq'"
            return 1
        fi
    done < "$scratch/want"
    directives "${2}asm-seq-not" "$1" > "$scratch/want"
    while IFS= read -r seq; do
        if has_sequence "$seq"; then
            fail "$name" "-S output unexpectedly contains the sequence '$seq'"
            return 1
        fi
    done < "$scratch/want"
}

# Checks the result of a run that must stop with trap reason $2 (run status in $3).
check_trap() {
    if [ "$3" -eq 0 ]; then
        fail "$name" "monitor exited 0, expected trap $2"
    elif grep -q '^Halted at ' "$scratch/run.out"; then
        fail "$name" "halted, expected trap $2"
    elif ! grep -q '^Faulted at ' "$scratch/run.out" ||
        ! grep -qx "CPU fault: Micro_Trap reason $2" "$scratch/run.err"; then
        fail "$name" "expected Micro_Trap reason $2, got: $(head -n 1 "$scratch/run.err")"
    else
        passed=$((passed + 1))
    fi
}

# Prints the program's expected trap reason, or nothing, and fails a malformed one.
trap_reason() {
    reason=$(directives trap "$1" | head -n 1)
    case $reason in
    '') ;;
    [0-9] | [0-9][0-9]) printf '%s\n' "$reason" ;;
    *) return 1 ;;
    esac
}

run_program() {
    name=$(basename "$1")$program_tag
    if ! reason=$(trap_reason "$1"); then
        fail "$name" "malformed // trap: (want a decimal reason)"
        return
    fi
    expect=$(directives expect "$1" | head -n 1)
    if [ -n "$reason" ] && [ -n "$expect" ]; then
        fail "$name" "// trap: and // expect: are exclusive"
        return
    fi
    [ -n "$reason" ] && expect=0x0
    case $expect in
    0x[0-9A-Fa-f] | 0x[0-9A-Fa-f][0-9A-Fa-f] | 0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | 0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f] | \
    0x[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f]) ;;
    *)
        fail "$name" "missing or malformed // expect: (want 0x and 1 to 8 hex digits)"
        return
        ;;
    esac
    rm -f "$scratch/out.c32n" "$scratch/screen.txt"
    with_files "$1" > "$scratch/with"
    { directives cc "$1"; [ -z "$program_extra" ] || printf '%s\n' "$program_extra"; } > "$scratch/opts"
    # shellcheck disable=SC2046
    if ! "$cc" --compile-all $(cat "$scratch/opts") -I "$include" -I "$kernel_include" "$1" $(cat "$scratch/with") \
        -o "$scratch/out.c32n" 2> "$scratch/err"; then
        fail "$name" "compile failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if [ ! -f "$scratch/out.c32n" ]; then
        fail "$name" "compiler exited 0 but wrote no output"
        return
    fi
    if ! check_assembly "$1"; then
        return
    fi
    status=0
    "$monitor" --native "$scratch/out.c32n" --max-clocks 50000000 \
        --text "$scratch/screen.txt" > "$scratch/run.out" 2> "$scratch/run.err" || status=$?
    if [ -n "$reason" ]; then
        check_trap "$1" "$reason" "$status"
        return
    fi
    if [ "$status" -ne 0 ]; then
        fail "$name" "run failed: $(head -n 1 "$scratch/run.err")"
        return
    fi
    want=$(printf '%08X' "$expect")
    if [ ! -f "$scratch/screen.txt" ]; then
        fail "$name" "monitor wrote no screen text"
    elif ! grep -q '^Halted at ' "$scratch/run.out"; then
        fail "$name" "did not halt"
    elif ! grep -q " TOS=$want\$" "$scratch/run.out"; then
        fail "$name" "expected TOS=$want, got: $(grep ' TOS=' "$scratch/run.out")"
    elif ! directives stacks "$1" | grep -q '^any$' &&
        ! grep -q " SP=00EFFFFC RP=01000000 " "$scratch/run.out"; then
        fail "$name" "stacks not balanced: $(grep ' TOS=' "$scratch/run.out")"
    elif ! check_screen "$1"; then
        fail "$name" "screen lines not found"
    else
        passed=$((passed + 1))
    fi
}
