# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Linked programs, sourced by run.sh, which defines fail, pass, directives, compile, run_image,
# result, has_entry and the variables used here. Each program is compiled file by file, linked
# by LD into one object, linked with the runtime by ELFLINK at 00100000 and run. It must halt
# with the TOS of its --compile-all build, and show the same screen.

# Builds $scratch/flat.c32n from the sources given, as one program.
build_flat() {
    "$cc" --compile-all -I "$include" -I "$kernel_include" "$@" -o "$scratch/flat.c32n" 2> "$scratch/err"
}

# check_linked NAME EXPECT OBJECT...: links the objects with LD, the result with the runtime
# with ELFLINK, and compares the run with the run of flat.c32n. EXPECT is the halt TOS that both
# must give, or empty.
check_linked() {
    name=$1
    expect=$2
    shift 2
    rm -f "$scratch/linked.o" "$scratch/prog.c32n"
    if ! "$ld" --nostdlib -o "$scratch/linked.o" "$@" 2> "$scratch/err"; then
        fail "$name" "ld failed: $(head -n 1 "$scratch/err")"
        return 1
    fi
    if ! "$elflink" -o "$scratch/prog.c32n" -base 00100000 "$scratch/linked.o" "$scratch/rt.o" \
        2> "$scratch/err"; then
        fail "$name" "elflink rejects the linked object: $(head -n 1 "$scratch/err")"
        return 1
    fi
    run_image "$scratch/flat.c32n" flat
    run_image "$scratch/prog.c32n" linked
    flat=$(result flat)
    got=$(result linked)
    if [ -n "$expect" ] && [ "$flat" != "$expect" ]; then
        fail "$name" "the --compile-all build gives '$flat', not $expect"
    elif [ "$got" != "$flat" ]; then
        fail "$name" "expected '$flat' as from the --compile-all build, got '$got'"
    elif ! cmp -s "$scratch/flat.txt" "$scratch/linked.txt"; then
        fail "$name" "the screen differs from the --compile-all build"
    else
        pass
        return 0
    fi
    return 1
}

# The fixtures: three objects in either position of the program object, a link of a linked
# object, which stays relocatable, and two objects.
run_fixture_programs() {
    expect=$(printf '%08X' "$(directives expect "$fixtures/main.c")")
    if ! build_flat "$fixtures/main.c" "$fixtures/count.c" "$fixtures/table.c"; then
        fail "three objects" "--compile-all failed: $(head -n 1 "$scratch/err")"
        return
    fi
    check_linked "three objects" "$expect" "$scratch/main.o" "$scratch/count.o" "$scratch/table.o"
    if grep -q "^$(directives screen "$fixtures/main.c")" "$scratch/linked.txt"; then
        pass
    else
        fail "three objects" "the screen does not show '$(directives screen "$fixtures/main.c")'"
    fi
    check_linked "program object last" "$expect" "$scratch/count.o" "$scratch/table.o" "$scratch/main.o"
    "$ld" --nostdlib -o "$scratch/three.o" "$scratch/main.o" "$scratch/count.o" "$scratch/table.o" 2> /dev/null
    check_linked "a linked object linked again" "$expect" "$scratch/three.o"

    expect=$(printf '%08X' "$(directives expect "$fixtures/pair.c")")
    if ! build_flat "$fixtures/pair.c" "$fixtures/count.c"; then
        fail "two objects" "--compile-all failed: $(head -n 1 "$scratch/err")"
        return
    fi
    check_linked "two objects" "$expect" "$scratch/pair.o" "$scratch/count.o"
}

# link_test_program FILE: a test program of the compiler with `// with:` files, compiled per
# file. With one program object it must run as its --compile-all build does. Files of
# top-level statements are each a program object, and then ld must refuse the set.
link_test_program() {
    file=$1
    name="program $(basename "$file")"
    dir=$(dirname "$file")
    count=0
    entries=0
    set --
    for source in "$file" $(directives with "$file" | sed "s|^|$dir/|"); do
        count=$((count + 1))
        if ! compile "$source" "$scratch/p$count.o"; then
            fail "$name" "$(basename "$source") did not compile: $(head -n 1 "$scratch/err")"
            return
        fi
        has_entry "$scratch/p$count.o" && entries=$((entries + 1))
        set -- "$@" "$scratch/p$count.o"
    done
    if [ "$entries" -gt 1 ]; then
        rm -f "$scratch/linked.o"
        if "$ld" --nostdlib -o "$scratch/linked.o" "$@" 2> "$scratch/err"; then
            fail "$name" "ld linked $entries program objects"
        elif [ -e "$scratch/linked.o" ] || ! grep -q "more than one program object" "$scratch/err"; then
            fail "$name" "ld did not refuse $entries program objects cleanly: $(head -n 1 "$scratch/err")"
        else
            pass
        fi
        return
    fi
    # shellcheck disable=SC2046
    if ! build_flat "$file" $(directives with "$file" | sed "s|^|$dir/|"); then
        fail "$name" "--compile-all failed: $(head -n 1 "$scratch/err")"
        return
    fi
    check_linked "$name" "" "$@" && linked_programs=$((linked_programs + 1))
}

run_program_tests() {
    linked_programs=0
    run_fixture_programs
    for file in "$root"/tests/compiler/programs/*.c "$root"/tests/compiler/programs/*.HC; do
        [ -n "$(directives with "$file")" ] || continue
        [ -z "$(directives cc "$file")" ] || continue
        link_test_program "$file"
    done
    if [ "$linked_programs" -lt 5 ]; then
        fail "compiler test programs" "only $linked_programs multi-file programs linked, expected 5 or more"
    fi
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
