# Option tests of the compiler test harness, sourced by run.sh, which defines fail and the
# variables used here: the image version of --isa, -nostart without _start, the options -c
# rejects with --isa=3, and an __interrupt function in C against its HolyC32 twin.

# Checks that the image $scratch/opt.c32n starts with the C32N header of version $2 (NAME $1).
options_header() {
    case $2 in
    2) printf 'C32N\002\000\000\000' > "$scratch/opt-header" ;;
    *) printf 'C32N\003\000\000\000' > "$scratch/opt-header" ;;
    esac
    if ! head -c 8 "$scratch/opt.c32n" | cmp -s - "$scratch/opt-header"; then
        fail "$1" "image does not start with the C32N v$2 header"
    else
        passed=$((passed + 1))
    fi
}

# Compiles return42.c with the options given into $scratch/opt.c32n.
options_compile() {
    rm -f "$scratch/opt.c32n"
    "$cc" "$@" -I "$include" "$here/programs/return42.c" -o "$scratch/opt.c32n" 2> "$scratch/err"
}

# Succeeds when a compile with the options given fails with exit status 1 and stderr has $1.
options_rejected() {
    text=$1
    shift
    status=0
    options_compile "$@" || status=$?
    [ "$status" -eq 1 ] && grep -Fq -- "$text" "$scratch/err" && [ ! -f "$scratch/opt.c32n" ]
}

run_option_isa() {
    if ! options_compile; then
        fail "isa default" "compile failed: $(head -n 1 "$scratch/err")"
    else
        options_header "isa default" 2
    fi
    if ! options_compile --isa=3; then
        fail "isa 3" "compile failed: $(head -n 1 "$scratch/err")"
    else
        options_header "isa 3" 3
    fi
    if ! "$cc" --isa=3 -S -I "$include" "$here/programs/return42.c" -o "$scratch/opt.s32" \
        2> "$scratch/err"; then
        fail "isa 3 -S" "compile failed: $(head -n 1 "$scratch/err")"
    elif [ "$(head -n 2 "$scratch/opt.s32" | tail -n 1)" != ".version 3" ]; then
        fail "isa 3 -S" "the assembly does not declare .version 3"
    else
        passed=$((passed + 1))
    fi
    for opt in --isa=1 --isa=4 --isa=; do
        if options_rejected "--isa must be 2 or 3" "$opt"; then
            passed=$((passed + 1))
        else
            fail "isa $opt" "not rejected with '--isa must be 2 or 3'"
        fi
    done
    if options_rejected "--isa=3 cannot be combined with -c" --isa=3 -c; then
        passed=$((passed + 1))
    else
        fail "isa 3 -c" "not rejected: ELF objects hold native ISA v2 code"
    fi
}

run_option_nostart() {
    if options_rejected "-nostart needs a definition of _start" -nostart; then
        passed=$((passed + 1))
    else
        fail "nostart" "a program without _start was not rejected: $(head -n 1 "$scratch/err")"
    fi
}

run_option_interrupt_twin() {
    if ! "$cc" -S -I "$include" "$here/options/handler.c" -o "$scratch/twin-c.s32" \
        2> "$scratch/err" ||
        ! "$cc" -S -I "$include" "$here/options/handler.HC" -o "$scratch/twin-hc.s32" \
            2> "$scratch/err"; then
        fail "interrupt twin" "compile failed: $(head -n 1 "$scratch/err")"
    elif ! grep -q '^    IRET$' "$scratch/twin-c.s32"; then
        fail "interrupt twin" "the C handler has no IRET"
    elif ! diff -u "$scratch/twin-hc.s32" "$scratch/twin-c.s32" > "$scratch/diff"; then
        fail "interrupt twin" "the C __interrupt handler compiles differently from HolyC32's"
        cat "$scratch/diff" >&2
    else
        passed=$((passed + 1))
    fi
}

run_option_tests() {
    run_option_isa
    run_option_nostart
    run_option_interrupt_twin
}
