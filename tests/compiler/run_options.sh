# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Compiler option checks, sourced by run.sh. Packed v6 is the sole native target.
# The default and explicit target have the same header, assembly and ELF markers.

options_header() {
    printf 'C32N\006\000\000\000' > "$scratch/opt-header"
    if ! head -c 8 "$scratch/opt.c32n" | cmp -s - "$scratch/opt-header"; then
        fail "$1" "image does not start with the C32N v6 header"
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
        options_header "isa default"
        cp "$scratch/opt.c32n" "$scratch/default.c32n"
    fi
    if ! options_compile --isa=6; then
        fail "isa 6" "compile failed: $(head -n 1 "$scratch/err")"
    elif ! cmp -s "$scratch/default.c32n" "$scratch/opt.c32n"; then
        fail "isa 6" "explicit and default image targets differ"
    else
        options_header "isa 6"
    fi
    if ! "$cc" --compile-all --isa=6 -S -I "$include" "$here/programs/return42.c" \
        -o "$scratch/opt.s32" 2> "$scratch/err"; then
        fail "isa 6 -S" "compile failed: $(head -n 1 "$scratch/err")"
    elif [ "$(head -n 2 "$scratch/opt.s32" | tail -n 1)" != ".version 6" ]; then
        fail "isa 6 -S" "the assembly does not declare .version 6"
    else
        passed=$((passed + 1))
    fi
    for opt in --isa=1 --isa=2 --isa=3 --isa=4 --isa=5 --isa=5.1 --isa=5.2 --isa=44 --isa=; do
        if options_rejected "--isa must be 6" "$opt"; then
            passed=$((passed + 1))
        else
            fail "isa $opt" "not rejected with '--isa must be 6'"
        fi
    done
    if ! options_compile --isa=6 -c || ! head -c 4 "$scratch/opt.c32n" | grep -q ELF ||
        [ "$(od -An -tx1 -j36 -N4 "$scratch/opt.c32n" | tr -d '[:space:]')" != 06000000 ]; then
        fail "isa 6 -c" "no packed ELF object: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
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
    if ! "$cc" --isa=6 -nostart -I "$include" "$scratch/start.c" -o "$scratch/start.o" \
        2> "$scratch/err" || ! elf_link "$scratch/start.o" "$scratch/rt.o"; then
        fail "nostart object" "build failed: $(head -n 1 "$scratch/err")"
    elif elf_run "$scratch/prog.c32n" start > /dev/null && [ "$(elf_result start)" != 0000002A ]; then
        fail "nostart object" "__cc_entry did not halt with _start's 42: '$(elf_result start)'"
    else
        passed=$((passed + 1))
    fi
    if ! "$cc" --isa=6 -nostart -I "$include" "$here/programs/return42.c" -o "$scratch/lib.o" \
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
        if ! "$cc" --isa=6 -S "$src" -o "$scratch/profile.s32" 2> "$scratch/err" ||
            ! grep -q '^    RDCTX\.short 15$' "$scratch/profile.s32" ||
            ! grep -q '^    RDCTX\.short 16$' "$scratch/profile.s32" ||
            ! grep -q '^    RDCTX\.short 17$' "$scratch/profile.s32" ||
            ! grep -q '^    RDCTX\.short 18$' "$scratch/profile.s32"; then
            fail "v6 $suffix context" "compile failed or omitted the read: $(head -n 1 "$scratch/err")"
        elif [ "$suffix" = HC ] && ! grep -q '^    WRCTX\.short 17$' "$scratch/profile.s32"; then
            fail "v6 HolyC32 context" "compile omitted the latch restore"
        else
            passed=$((passed + 1))
        fi
    done
    for code in 19 31; do
        printf 'unsigned int read_fault(void) { return __builtin_rdctx(%s); }\n' "$code" > "$scratch/profile.c"
        if "$cc" --isa=6 --check "$scratch/profile.c" 2> "$scratch/err" ||
            ! grep -Fq 'needs a context register code from 0 to 18' "$scratch/err"; then
            fail "v6 C RDCTX $code" "missing diagnostic for an unavailable context selector"
        else
            passed=$((passed + 1))
        fi
    done
    for code in 8 15 16 18 31; do
        printf 'U0 WriteFault() { asm { LIT 0; WRCTX %s } }\n' "$code" > "$scratch/profile.HC"
        if "$cc" --isa=6 --check "$scratch/profile.HC" 2> "$scratch/err" ||
            ! grep -Fq 'context code must be 0 to 7, 11 to 14 or 17' "$scratch/err"; then
            fail "v6 HolyC32 WRCTX $code" "missing diagnostic for an unavailable context selector"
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
    if ! "$cc" --isa=6 -S "$scratch/profile-switch.c" -o "$scratch/profile-switch.s32" 2> "$scratch/err" ||
        [ "$(grep -c '^    WRCTX\.short 17$' "$scratch/profile-switch.s32")" -ne 2 ] ||
        ! grep -q '^    RDCTX\.short 17$' "$scratch/profile-switch.s32" ||
        ! grep -q '^    WRCTX\.short 11$' "$scratch/profile-switch.s32"; then
        fail "v6 C context switch" "compile failed or omitted fault context: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
    printf 'void write_high(void) { __builtin_wrctx(16, 0); }\n' > "$scratch/readonly-context.c"
    if "$cc" --isa=6 --check "$scratch/readonly-context.c" 2> "$scratch/err" ||
        ! grep -Fq 'needs a context register code from 0 to 7, 11 to 14 or 17' "$scratch/err"; then
        fail "v6 C WRCTX" "missing diagnostic for a read-only context selector"
    else
        passed=$((passed + 1))
    fi
}

# The presence and value of the target macro follow physical-frame selection in both dialects.
run_option_frames_macro() {
    cat > "$scratch/frame-policy.c" <<'PROGRAM'
#ifdef __CONS32_FRAMES__
__CONS32_FRAMES__
#else
absent
#endif
PROGRAM
    for dialect in -std=c -HC; do
        if "$cc" "$dialect" -E "$scratch/frame-policy.c" -o "$scratch/plain.i" &&
            "$cc" "$dialect" -E --frames "$scratch/frame-policy.c" -o "$scratch/frames.i" &&
            [ "$(tr -d '[:space:]' < "$scratch/plain.i")" = absent ] &&
            [ "$(tr -d '[:space:]' < "$scratch/frames.i")" = 1 ]; then
            passed=$((passed + 1))
        else
            fail "$dialect --frames" "unexpected __CONS32_FRAMES__ expansion"
        fi
    done
}

run_option_tests() {
    run_option_frames_macro
    run_option_single_file
    run_option_cli
    run_option_isa
    run_option_context_profile
    run_option_profile_switch
    run_option_nostart
    run_option_interrupt_twin
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
