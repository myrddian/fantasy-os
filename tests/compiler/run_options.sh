# Option tests of the compiler test harness, sourced by run.sh, which defines fail and the
# variables used here: the image version of --isa, -nostart without _start, the options -c
# rejects with --isa=3 and --isa=4, and an __interrupt function in C against its HolyC32 twin.

# Checks that the image $scratch/opt.c32n starts with the C32N header of version $2 (NAME $1).
options_header() {
    case $2 in
    2) printf 'C32N\002\000\000\000' > "$scratch/opt-header" ;;
    3) printf 'C32N\003\000\000\000' > "$scratch/opt-header" ;;
    *) printf 'C32N\004\000\000\000' > "$scratch/opt-header" ;;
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
    "$cc" --compile-all "$@" -I "$include" "$here/programs/return42.c" -o "$scratch/opt.c32n" 2> "$scratch/err"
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
    if ! options_compile --isa=4; then
        fail "isa 4" "compile failed: $(head -n 1 "$scratch/err")"
    else
        options_header "isa 4" 4
    fi
    for version in 3 4; do
        if ! "$cc" --compile-all --isa=$version -S -I "$include" "$here/programs/return42.c" \
            -o "$scratch/opt.s32" 2> "$scratch/err"; then
            fail "isa $version -S" "compile failed: $(head -n 1 "$scratch/err")"
        elif [ "$(head -n 2 "$scratch/opt.s32" | tail -n 1)" != ".version $version" ]; then
            fail "isa $version -S" "the assembly does not declare .version $version"
        else
            passed=$((passed + 1))
        fi
    done
    for opt in --isa=1 --isa=5 --isa=44 --isa=; do
        if options_rejected "--isa must be 2, 3 or 4" "$opt"; then
            passed=$((passed + 1))
        else
            fail "isa $opt" "not rejected with '--isa must be 2, 3 or 4'"
        fi
    done
    for version in 3 4; do
        if options_rejected "--isa=$version needs --compile-all and no -c" --isa=$version -c; then
            passed=$((passed + 1))
        else
            fail "isa $version -c" "not rejected: ELF objects hold native ISA v2 code"
        fi
    done
}

run_option_nostart() {
    if options_rejected "-nostart needs a definition of _start" -nostart; then
        passed=$((passed + 1))
    else
        fail "nostart" "a program without _start was not rejected: $(head -n 1 "$scratch/err")"
    fi
}

run_option_interrupt_twin() {
    if ! "$cc" --compile-all -S -I "$include" "$here/options/handler.c" -o "$scratch/twin-c.s32" \
        2> "$scratch/err" ||
        ! "$cc" --compile-all -S -I "$include" "$here/options/handler.HC" -o "$scratch/twin-hc.s32" \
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

# The per-file default and --compile-all.
run_option_cli() {
    printf 'int helper(void);\nint main(void) { return helper(); }\n' > "$scratch/a.c"
    printf 'int helper(void) { return 7; }\n' > "$scratch/b.c"
    two="$scratch/a.c $scratch/b.c"
    status=0
    # shellcheck disable=SC2086
    "$cc" -I "$include" $two -o "$scratch/two.out" 2> "$scratch/err" || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq -- "--compile-all" "$scratch/err" ||
        [ -f "$scratch/two.out" ]; then
        fail "cli two inputs" "not rejected with a message naming --compile-all"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" -c -I "$include" "$here/programs/return42.c" -o "$scratch/c.o" 2> "$scratch/err" ||
        ! head -c 4 "$scratch/c.o" | grep -q ELF; then
        fail "cli -c" "-c on one file did not write an object"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" -I "$include" "$here/programs/return42.c" -o "$scratch/x.c32n" 2> "$scratch/err" ||
        ! head -c 4 "$scratch/x.c32n" | grep -q ELF ||
        ! grep -Fq "is an ELF object; use --compile-all" "$scratch/err"; then
        fail "cli -o" "-o x.c32n did not write an object with a warning"
    else
        passed=$((passed + 1))
    fi
    # shellcheck disable=SC2086
    if ! "$cc" --compile-all -I "$include" $two -o "$scratch/all.c32n" 2> "$scratch/err" ||
        head -c 4 "$scratch/all.c32n" | grep -q ELF; then
        fail "cli compile-all" "two inputs did not write an image: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
    if "$cc" --isa=3 -I "$include" "$here/programs/return42.c" -o "$scratch/x.o" 2> "$scratch/err"; then
        fail "cli isa 3 per file" "accepted"
    else
        passed=$((passed + 1))
    fi
}

# One file with -S, --check, -E and -c together with them, no --compile-all.
run_option_single_file() {
    src="$here/programs/return42.c"
    mkdir "$scratch/single"
    if ! (cd "$scratch/single" && "$cc" -S -I "$include" "$src") 2> "$scratch/err" ||
        [ "$(ls "$scratch/single")" != a.s32 ]; then
        fail "cli -S one file" "did not write only a.s32: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" -c -S -I "$include" "$src" -o "$scratch/cs.s32" 2> "$scratch/err" ||
        ! grep -q '^\.version' "$scratch/cs.s32"; then
        fail "cli -c -S one file" "-c with -S was not ignored"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" --check -I "$include" "$src" 2> "$scratch/err" || [ -s "$scratch/err" ]; then
        fail "cli --check one file" "failed or was noisy: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" -c -E -I "$include" "$src" -o "$scratch/e.i" 2> "$scratch/err" || [ ! -s "$scratch/e.i" ]; then
        fail "cli -c -E one file" "-c with -E was not ignored"
    else
        passed=$((passed + 1))
    fi
}

run_option_tests() {
    run_option_single_file
    run_option_cli
    run_option_isa
    run_option_nostart
    run_option_interrupt_twin
}
