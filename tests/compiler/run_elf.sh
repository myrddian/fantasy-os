# ELF object tests of the compiler test harness (spec/abi/elf-v1.md), sourced by run.sh, which
# defines fail, directives, with_files and the variables used here, plus elflink, the host test
# linker. The runtime is compiled once with -c. Every program in programs/ is then compiled
# with -c, linked with the runtime object at 00100000 and run, and must give the result of its
# C32N build: the same halt TOS, or the same trap, and the same screen text. readelf (or
# greadelf), when present, must accept every object.

elf_base=00100000
elf_readelf=$(command -v readelf || command -v greadelf || true)

# Runs IMAGE on the monitor into $scratch/PREFIX.{out,err,txt} and prints its status.
elf_run() {
    status=0
    "$monitor" --native "$1" --max-clocks 50000000 --text "$scratch/$2.txt" \
        > "$scratch/$2.out" 2> "$scratch/$2.err" || status=$?
    printf '%s\n' "$status"
}

# Prints the halt TOS of a run, or the first error line when it did not halt.
elf_result() {
    if grep -q '^Halted at ' "$scratch/$1.out"; then
        sed -n 's/.* TOS=\([0-9A-F]*\).*/\1/p' "$scratch/$1.out"
    else
        printf 'no halt: %s\n' "$(head -n 1 "$scratch/$1.err")"
    fi
}

# Succeeds when readelf is absent or accepts OBJECT with nothing on stderr.
elf_readelf_ok() {
    [ -n "$elf_readelf" ] || return 0
    "$elf_readelf" -h -S -r "$1" > "$scratch/readelf.out" 2> "$scratch/readelf.err" &&
        [ ! -s "$scratch/readelf.err" ]
}

# Compiles FILE and its `// with:` files with -c to $scratch/prog.o.
elf_compile() {
    with_files "$1" > "$scratch/with"
    # shellcheck disable=SC2046
    "$cc" -c -I "$include" "$1" $(cat "$scratch/with") -o "$scratch/prog.o" 2> "$scratch/err"
}

elf_link() {
    "$elflink" -o "$scratch/prog.c32n" -base "$elf_base" "$scratch/prog.o" "$scratch/rt.o" \
        2> "$scratch/err"
}

run_elf_program() {
    name="elf $(basename "$1")"
    rm -f "$scratch/prog.o" "$scratch/prog.c32n" "$scratch/flat.txt" "$scratch/elf.txt"
    # shellcheck disable=SC2046
    if ! "$cc" -I "$include" "$1" $(with_files "$1") -o "$scratch/flat.c32n" 2> "$scratch/err"; then
        fail "$name" "C32N build failed: $(head -n 1 "$scratch/err")"
    elif ! elf_compile "$1"; then
        fail "$name" "-c failed: $(head -n 1 "$scratch/err")"
    elif ! elf_readelf_ok "$scratch/prog.o"; then
        fail "$name" "readelf rejects the object: $(head -n 1 "$scratch/readelf.err")"
    elif ! elf_link; then
        fail "$name" "elflink failed: $(head -n 1 "$scratch/err")"
    else
        flat_status=$(elf_run "$scratch/flat.c32n" flat)
        elf_status=$(elf_run "$scratch/prog.c32n" elf)
        flat=$(elf_result flat)
        got=$(elf_result elf)
        if [ "$flat_status" -ne 0 ] && [ "$elf_status" -eq 0 ]; then
            fail "$name" "the C32N build stopped with status $flat_status, the ELF build with 0"
        elif [ "$got" != "$flat" ]; then
            fail "$name" "expected '$flat' as from the C32N build, got '$got'"
        elif ! cmp -s "$scratch/flat.txt" "$scratch/elf.txt"; then
            fail "$name" "the screen differs from the C32N build"
        else
            passed=$((passed + 1))
        fi
    fi
}

# &array[3] in a static initializer: one R_CONS32_32 in .rel.data naming array, 12 in place.
run_elf_addend() {
    name="elf addend"
    file="$here/elf/addend.c"
    expect=$(printf '%08X' "$(directives expect "$file")")
    if ! elf_compile "$file" || ! elf_link; then
        fail "$name" "build failed: $(head -n 1 "$scratch/err")"
        return
    fi
    elf_run "$scratch/prog.c32n" elf > /dev/null
    if [ "$(elf_result elf)" != "$expect" ]; then
        fail "$name" "expected TOS=$expect, got '$(elf_result elf)'"
    elif [ -z "$elf_readelf" ]; then
        echo "note: readelf not found, skipping the addend byte check" >&2
        passed=$((passed + 1))
    elif ! "$elf_readelf" -r "$scratch/prog.o" | grep -A 2 "'.rel.data'" | grep -q ' array$' ||
        ! "$elf_readelf" -x .data "$scratch/prog.o" | grep -q ' 0c000000 '; then
        fail "$name" "no relocation naming array with the in-place addend 0c000000"
    else
        passed=$((passed + 1))
    fi
}

# Option combinations that -c rejects, and a link with an undefined symbol.
run_elf_errors() {
    for opt in -S -E; do
        if "$cc" -c "$opt" -I "$include" "$here/programs/return42.c" -o "$scratch/x" \
            2> "$scratch/err"; then
            fail "elf -c $opt" "accepted"
        elif ! grep -q -- "-c" "$scratch/err"; then
            fail "elf -c $opt" "no diagnostic naming -c"
        else
            passed=$((passed + 1))
        fi
    done
    if ! elf_compile "$here/elf/unresolved.c"; then
        fail "elf unresolved" "-c failed: $(head -n 1 "$scratch/err")"
    elif elf_link; then
        fail "elf unresolved" "elflink accepted an undefined symbol"
    elif ! grep -q "elf_missing_function" "$scratch/err"; then
        fail "elf unresolved" "elflink did not name the symbol: $(head -n 1 "$scratch/err")"
    else
        passed=$((passed + 1))
    fi
}

run_elf_tests() {
    rt="$root/compiler/runtime"
    if ! "$cc" -c -I "$include" "$rt/string.c" "$rt/malloc.c" "$rt/print.c" "$rt/console.c" \
        -o "$scratch/rt.o" 2> "$scratch/err"; then
        fail "elf runtime" "-c failed: $(head -n 1 "$scratch/err")"
        return
    fi
    if ! elf_readelf_ok "$scratch/rt.o"; then
        fail "elf runtime" "readelf rejects the object: $(head -n 1 "$scratch/readelf.err")"
    fi
    [ -n "$elf_readelf" ] || echo "note: readelf not found, skipping the readelf checks" >&2
    for file in "$here"/programs/*.c "$here"/programs/*.HC; do
        [ -f "$file" ] && run_elf_program "$file"
    done
    run_elf_addend
    run_elf_errors
}
