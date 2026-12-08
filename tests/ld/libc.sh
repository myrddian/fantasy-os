# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# The C library and ld's library options (spec/abi/elf-v1.md#the-c-library), sourced by run.sh,
# which defines fail, pass, directives, compile, run_image, result, has_entry, symbols_of,
# names_where and expect_names, and $libc, the C library object. A program linked with
# --libc runs under ELFLINK with fake_kernel.o, which gives the library its first run, so the
# library's start-up, heap, exit and abort run for real.

# The names that the C library keeps global, sorted.
LIBC_API="__cc_libc_init abort abs calloc exit free malloc memchr memcmp memcpy memmove memset realloc \
strcat strchr strcmp strcpy strlen strncmp strncpy strrchr"

# expect_raw NAME LINE ARG...: ld ARG..., with no library option added, must exit 1, write no
# $scratch/out.o and print exactly LINE on stderr.
expect_raw() {
    name=$1
    line=$2
    shift 2
    rm -f "$scratch/out.o"
    status=0
    "$ld" "$@" 2> "$scratch/err" || status=$?
    if [ "$status" -ne 1 ]; then
        fail "$name" "exit status $status, expected 1"
    elif [ -e "$scratch/out.o" ]; then
        fail "$name" "ld wrote an output file"
    elif [ "$(head -n 1 "$scratch/err")" != "$line" ]; then
        fail "$name" "expected '$line', got '$(head -n 1 "$scratch/err")'"
    else
        pass
    fi
}

# The library object itself: no entry, and exactly the API global.
check_libc_object() {
    if has_entry "$libc"; then
        fail "libc.o" "the C library defines __cc_entry"
    elif ! symbols_of "$libc"; then
        fail "libc.o" "cannot read the C library: $(head -n 1 "$scratch/err")"
    else
        pass
        expect_names "libc.o globals" '$2 == "G" && $3 != "UND"' "$LIBC_API"
        expect_names "libc.o imports" '$3 == "UND"' "PagesGive PagesTake ProgramLock ProgramUnlock TaskExit TaskId TaskMem cons32_puts"
    fi
}

# link_with_libc NAME SOURCE: compiles SOURCE, links it with the C library into
# $scratch/NAME.o and that with fake_kernel.o and the runtime into $scratch/NAME.c32n.
link_with_libc() {
    if ! compile "$2" "$scratch/$1-main.o"; then
        fail "libc $1" "$(basename "$2") did not compile: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! "$ld" --libc "$libc" -o "$scratch/$1.o" "$scratch/$1-main.o" 2> "$scratch/err"; then
        fail "libc $1" "ld --libc failed: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! "$elflink" -o "$scratch/$1.c32n" -base 00100000 "$scratch/$1.o" "$scratch/fake.o" "$scratch/rt.o" \
        2> "$scratch/err"; then
        fail "libc $1" "elflink rejects the linked program: $(head -n 1 "$scratch/err")"
        return 1
    fi
}

# run_with_libc NAME: links fixtures/NAME.c with the C library, runs it and checks its halt TOS
# and the screen line that its `// screen:` directive names, if any.
run_with_libc() {
    source="$fixtures/$1.c"
    link_with_libc "$1" "$source" || return
    run_image "$scratch/$1.c32n" "$1"
    want=$(printf '%08X' "$(directives expect "$source")")
    screen=$(directives screen "$source")
    if [ "$(result "$1")" != "$want" ]; then
        fail "libc $1" "expected TOS=$want, got '$(result "$1")'"
    elif [ -n "$screen" ] && ! grep -q "^$screen" "$scratch/$1.txt"; then
        fail "libc $1" "the screen does not show '$screen'"
    else
        pass
    fi
}

# A link with the library resolves the library's names inside the program, which imports only
# kernel calls and alloc.c's fake_first_run; --nostdlib leaves them undefined.
check_libc_resolution() {
    if ! symbols_of "$scratch/alloc.o"; then
        fail "libc resolution" "cannot read the linked program: $(head -n 1 "$scratch/err")"
        return
    fi
    expect_names "libc malloc defined" '$3 != "UND" && $5 == "malloc"' "malloc"
    expect_names "libc imports" '$3 == "UND"' \
        "PagesGive PagesTake ProgramLock ProgramUnlock TaskExit TaskId TaskMem cons32_puts fake_first_run"
    expect_names "libc globals" '$2 == "G" && $3 != "UND"' "__cc_entry"
    if ! "$ld" --nostdlib -o "$scratch/bare.o" "$scratch/alloc-main.o" 2> "$scratch/err" ||
        ! symbols_of "$scratch/bare.o"; then
        fail "--nostdlib" "the link failed: $(head -n 1 "$scratch/err")"
        return
    fi
    expect_names "--nostdlib imports" '$3 == "UND"' \
        "__cc_libc_init calloc fake_first_run free malloc memset realloc"
}

# Two links of the same inputs, the library at two paths, give the same bytes.
check_libc_determinism() {
    cp "$libc" "$scratch/copy-of-libc.o"
    "$ld" --libc "$libc" -o "$scratch/libc-once.o" "$scratch/alloc-main.o" 2> /dev/null
    "$ld" --libc "$scratch/copy-of-libc.o" -o "$scratch/libc-twice.o" "$scratch/alloc-main.o" 2> /dev/null
    if [ ! -s "$scratch/libc-once.o" ] || ! cmp -s "$scratch/libc-once.o" "$scratch/libc-twice.o"; then
        fail "libc determinism" "two links with the C library differ"
    else
        pass
    fi
}

check_libc_failures() {
    out="$scratch/out.o"
    main="$scratch/alloc-main.o"
    usage='usage: ld [--libc FILE | --nostdlib | --library] [--export NAME]... -o OUT OBJ...'
    expect_raw "no C library" "ld: no C library; pass --libc FILE or --nostdlib" -o "$out" "$main"
    expect_raw "--libc and --nostdlib" "$usage" --libc "$libc" --nostdlib -o "$out" "$main"
    expect_raw "--libc twice" "$usage" --libc "$libc" --libc "$libc" -o "$out" "$main"
    expect_raw "--library and --libc" "$usage" --library --libc "$libc" -o "$out" "$scratch/count.o"
    expect_raw "missing C library" "ld: $scratch/none.o: cannot read" --libc "$scratch/none.o" -o "$out" "$main"
    expect_raw "C library with an entry" \
        "ld: more than one program object defines __cc_entry: $main $scratch/pair.o" \
        --libc "$scratch/pair.o" -o "$out" "$main"
    expect_raw "--library with a program object" \
        "ld: --library: a program object defines __cc_entry: $scratch/pair.o" \
        --library -o "$out" "$scratch/count.o" "$scratch/pair.o"
}

# --library merges library objects into one, whose globals are the --export names.
check_library_mode() {
    rm -f "$scratch/lib.o"
    if ! "$ld" --library --export add -o "$scratch/lib.o" "$scratch/count.o" "$scratch/table.o" \
        2> "$scratch/err" || ! symbols_of "$scratch/lib.o"; then
        fail "--library" "the link failed: $(head -n 1 "$scratch/err")"
        return
    fi
    expect_names "--library globals" '$2 == "G" && $3 != "UND"' "add"
    check_symbol_order "--library symbol order"
    if has_entry "$scratch/lib.o"; then
        fail "--library entry" "the library defines __cc_entry"
    else
        pass
    fi
}

run_libc_tests() {
    if ! "$cc" -I "$include" -I "$root/kernel/include" "$fixtures/fake_kernel.c" -o "$scratch/fake.o" \
        2> "$scratch/err"; then
        fail "libc" "fake_kernel.c did not compile: $(head -n 1 "$scratch/err")"
        return
    fi
    check_libc_object
    for name in alloc misuse shadow custom_init; do
        run_with_libc "$name"
    done
    check_libc_resolution
    check_libc_determinism
    check_libc_failures
    check_library_mode
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
