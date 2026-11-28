# Option tests of the compiler test harness, sourced by run.sh, which defines fail and the
# variables used here: the image version of --isa, -nostart without _start and in objects, -c
# with --isa=3, which it rejects, and --isa=4, and an __interrupt function in C against its
# HolyC32 twin.

# Checks that the image $scratch/opt.c32n starts with the C32N header of version $2 (NAME $1).
options_header() {
    case $2 in
    2) printf 'C32N\002\000\000\000' > "$scratch/opt-header" ;;
    3) printf 'C32N\003\000\000\000' > "$scratch/opt-header" ;;
    4) printf 'C32N\004\000\000\000' > "$scratch/opt-header" ;;
    5) printf 'C32N\005\000\000\000' > "$scratch/opt-header" ;;
    5.1) printf 'C32N\005\001\000\000' > "$scratch/opt-header" ;;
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
    if ! options_compile --isa=5; then
        fail "isa 5" "compile failed: $(head -n 1 "$scratch/err")"
    else
        options_header "isa 5" 5
    fi
    if ! options_compile --isa=5.1; then
        fail "isa 5.1" "compile failed: $(head -n 1 "$scratch/err")"
    else
        options_header "isa 5.1" 5.1
    fi
    for version in 3 4 5 5.1; do
        if ! "$cc" --compile-all --isa=$version -S -I "$include" "$here/programs/return42.c" \
            -o "$scratch/opt.s32" 2> "$scratch/err"; then
            fail "isa $version -S" "compile failed: $(head -n 1 "$scratch/err")"
        elif [ "$(head -n 2 "$scratch/opt.s32" | tail -n 1)" != ".version $version" ]; then
            fail "isa $version -S" "the assembly does not declare .version $version"
        else
            passed=$((passed + 1))
        fi
    done
    for opt in --isa=1 --isa=5.2 --isa=6 --isa=44 --isa=; do
        if options_rejected "--isa must be 2, 3, 4, 5 or 5.1" "$opt"; then
            passed=$((passed + 1))
        else
            fail "isa $opt" "not rejected with '--isa must be 2, 3, 4, 5 or 5.1'"
        fi
    done
    if options_rejected "--isa=3 needs --compile-all and no -c" --isa=3 -c; then
        passed=$((passed + 1))
    else
        fail "isa 3 -c" "accepted an ISA v3 ELF object"
    fi
    for version in 4 5 5.1; do
        if ! options_compile --isa=$version -c || ! head -c 4 "$scratch/opt.c32n" | grep -q ELF; then
            fail "isa $version -c" "no object for a v$version machine: $(head -n 1 "$scratch/err")"
        else
            passed=$((passed + 1))
        fi
    done
}

run_option_nostart() {
    if options_rejected "-nostart needs a definition of _start" -nostart; then
        passed=$((passed + 1))
    else
        fail "nostart" "a program without _start was not rejected: $(head -n 1 "$scratch/err")"
    fi
    # Per file, -nostart makes the file that defines _start the program object, whose __cc_entry
    # is CALL _start; HALT, so it halts with 42 and main is never called. A file without _start
    # is a library object. The runtime object is run_elf.sh's.
    printf 'int main(void) { return 1; }\nint _start(void) { return 42; }\n' > "$scratch/start.c"
    rm -f "$scratch/prog.c32n"
    if ! "$cc" --isa=4 -nostart -I "$include" "$scratch/start.c" -o "$scratch/start.o" \
        2> "$scratch/err" || ! elf_link "$scratch/start.o" "$scratch/rt.o"; then
        fail "nostart object" "build failed: $(head -n 1 "$scratch/err")"
    elif elf_run "$scratch/prog.c32n" start > /dev/null && [ "$(elf_result start)" != 0000002A ]; then
        fail "nostart object" "__cc_entry did not halt with _start's 42: '$(elf_result start)'"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" --isa=4 -nostart -I "$include" "$here/programs/return42.c" -o "$scratch/lib.o" \
        2> "$scratch/err" || elf_has_entry "$scratch/lib.o"; then
        fail "nostart library" "a file without _start has an entry or failed: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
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

run_option_context_profile() {
    cat > "$scratch/profile.c" <<'PROGRAM'
unsigned int read_fault(void) {
    return __builtin_rdctx(11) + __builtin_rdctx(12) + __builtin_rdctx(13) +
           __builtin_rdctx(14) + __builtin_rdctx(15) + __builtin_rdctx(16) +
           __builtin_rdctx(17) + __builtin_rdctx(18);
}
PROGRAM
    cat > "$scratch/profile.HC" <<'PROGRAM'
U0 WriteFault() {
    asm {
        RDCTX 15; DROP
        RDCTX 16; DROP
        RDCTX 17; DROP
        RDCTX 18; DROP
        LIT 0; WRCTX 17
        LIT 0; WRCTX 11
        LIT 0; WRCTX 12
        LIT 0; WRCTX 13
        LIT 0; WRCTX 14
    }
}
PROGRAM
    for suffix in c HC; do
        src="$scratch/profile.$suffix"
        if ! "$cc" --isa=5.1 -S "$src" -o "$scratch/profile.s32" 2> "$scratch/err" ||
            ! grep -q '^    RDCTX 15$' "$scratch/profile.s32" ||
            ! grep -q '^    RDCTX 16$' "$scratch/profile.s32" ||
            ! grep -q '^    RDCTX 17$' "$scratch/profile.s32" ||
            ! grep -q '^    RDCTX 18$' "$scratch/profile.s32"; then
            fail "v5.1 $suffix context" "compile failed or omitted the read: $(head -n 1 "$scratch/err")"
        elif [ "$suffix" = HC ] && ! grep -q '^    WRCTX 17$' "$scratch/profile.s32"; then
            fail "v5.1 HolyC32 context" "compile omitted the latch restore"
        elif "$cc" --isa=5 --check "$src" 2> "$scratch/err"; then
            fail "v5.0 $suffix context" "accepted v5.1 context registers"
        else
            passed=$((passed + 1))
        fi
    done
    for code in 19 31; do
        printf 'unsigned int read_fault(void) { return __builtin_rdctx(%s); }\n' "$code" > "$scratch/profile.c"
        if "$cc" --isa=5.1 --check "$scratch/profile.c" 2> "$scratch/err" ||
            ! grep -Fq 'needs a context register code from 0 to 18' "$scratch/err"; then
            fail "v5.1 C RDCTX $code" "missing diagnostic for an unavailable context selector"
        else
            passed=$((passed + 1))
        fi
    done
    for code in 8 15 16 18 31; do
        printf 'U0 WriteFault() { asm { LIT 0; WRCTX %s } }\n' "$code" > "$scratch/profile.HC"
        if "$cc" --isa=5.1 --check "$scratch/profile.HC" 2> "$scratch/err" ||
            ! grep -Fq 'context code must be 0 to 7, 11 to 14 or 17' "$scratch/err"; then
            fail "v5.1 HolyC32 WRCTX $code" "missing diagnostic for an unavailable context selector"
        else
            passed=$((passed + 1))
        fi
    done
}

run_option_profile_switch() {
    cat > "$scratch/profile-switch.c" <<'PROGRAM'
void swap_profile(unsigned int *save, unsigned int *load) {
    __builtin_wrctx(17, 123);
    __builtin_switch_context_v5_1(save, load);
}
PROGRAM
    if ! "$cc" --isa=5.1 -S "$scratch/profile-switch.c" -o "$scratch/profile-switch.s32" 2> "$scratch/err" ||
        [ "$(grep -c '^    WRCTX 17$' "$scratch/profile-switch.s32")" -ne 2 ] ||
        ! grep -q '^    RDCTX 17$' "$scratch/profile-switch.s32" ||
        ! grep -q '^    WRCTX 11$' "$scratch/profile-switch.s32"; then
        fail "v5.1 C context switch" "compile failed or omitted fault context: $(head -n 1 "$scratch/err")"
    elif "$cc" --isa=5 --check "$scratch/profile-switch.c" 2> "$scratch/err" ||
        ! grep -Fq 'needs native ISA v5.1; compile with --isa=5.1' "$scratch/err"; then
        fail "v5.0 C context switch" "missing profile requirement"
    else
        passed=$((passed + 1))
    fi
    printf 'void write_high(void) { __builtin_wrctx(16, 0); }\n' > "$scratch/readonly-context.c"
    if "$cc" --isa=5.1 --check "$scratch/readonly-context.c" 2> "$scratch/err" ||
        ! grep -Fq 'needs a context register code from 0 to 7, 11 to 14 or 17' "$scratch/err"; then
        fail "v5.1 C WRCTX" "missing diagnostic for a read-only context selector"
    else
        passed=$((passed + 1))
    fi
}

run_option_tests() {
    run_option_single_file
    run_option_cli
    run_option_isa
    run_option_context_profile
    run_option_profile_switch
    run_option_nostart
    run_option_interrupt_twin
}
