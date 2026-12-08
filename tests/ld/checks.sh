# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Symbol tables, determinism and failures of ld, sourced by run.sh, which defines fail, pass,
# compile and the variables used here. The fixture objects are in $scratch.

# Prints the symbol table of OBJECT into $scratch/syms through SYMBOLS.
symbols_of() {
    "$symbols" "$1" > "$scratch/syms" 2> "$scratch/err"
}

# Prints the sorted names of the symbols of $scratch/syms that awk CONDITION selects, on one
# line. The fields are index, binding, section, value and name.
names_where() {
    awk "$1 { print \$5 }" "$scratch/syms" | sort | tr '\n' ' ' | sed 's/ $//'
}

# expect_names NAME CONDITION WANT
expect_names() {
    got=$(names_where "$2")
    if [ "$got" = "$3" ]; then
        pass
    else
        fail "$1" "expected '$3', got '$got'"
    fi
}

# Locals come before .symtab's sh_info and globals from it on.
check_symbol_order() {
    first=$(sed -n 's/^first_global //p' "$scratch/syms")
    misplaced=$(awk -v first="$first" 'NR > 1 && (($1 < first) != ($2 == "L")) { print $5 }' "$scratch/syms")
    if [ -z "$first" ] || [ -n "$misplaced" ]; then
        fail "$1" "symbols on the wrong side of sh_info $first: $misplaced"
    else
        pass
    fi
}

run_symbol_tests() {
    if ! symbols_of "$scratch/three.o"; then
        fail "symbols" "cannot read the linked object: $(head -n 1 "$scratch/err")"
        return
    fi
    expect_names "default exports" '$2 == "G" && $3 != "UND"' "__cc_entry"
    expect_names "imports" '$3 == "UND"' "Print __cc_libc_init memset strlen"
    expect_names "undefined locals" '$3 == "UND" && $2 == "L"' ""
    expect_names "localised globals" '$2 == "L" && ($5 == "main" || $5 == "bump" || $5 == "ops")' \
        "bump main ops"
    check_symbol_order "symbol order"
    # count.c and table.c each have a static step, which both name __S1_step, and main.c and
    # count.c a static counter in .data.
    expect_names "two steps" '$2 == "L" && $3 == "1" && $5 ~ /^__S[0-9]+_step$/' "__S1_step __S1_step"
    for local in step counter; do
        if [ "$(awk "\$2 == \"L\" && \$5 ~ /^__S[0-9]+_$local\$/ { print \$4 }" "$scratch/syms" |
            sort -u | wc -l | tr -d ' ')" != 2 ]; then
            fail "two ${local}s" "expected two local ${local}s at two addresses"
        else
            pass
        fi
    done

    rm -f "$scratch/exported.o"
    if ! "$ld" --nostdlib --export table_sum -o "$scratch/exported.o" --export bump "$scratch/main.o" \
        "$scratch/count.o" "$scratch/table.o" 2> "$scratch/err" || ! symbols_of "$scratch/exported.o"; then
        fail "--export" "the link failed: $(head -n 1 "$scratch/err")"
        return
    fi
    expect_names "--export" '$2 == "G" && $3 != "UND"' "__cc_entry bump table_sum"
    check_symbol_order "--export symbol order"
    if [ -z "$elf_readelf" ]; then
        echo "SKIPPED ld readelf: neither readelf nor greadelf is installed" >&2
    elif ! "$elf_readelf" -h -S -s -r "$scratch/exported.o" > /dev/null 2> "$scratch/err"; then
        fail "readelf" "readelf rejects the linked object: $(head -n 1 "$scratch/err")"
    elif [ -s "$scratch/err" ]; then
        fail "readelf" "readelf warns: $(head -n 1 "$scratch/err")"
    else
        pass
    fi
    run_heap_pages_tests
}

# __cc_heap_pages stays global without --export, as __cc_entry does, and --export of it is
# accepted and changes nothing. main stays local.
run_heap_pages_tests() {
    for exports in "" "--export __cc_heap_pages"; do
        rm -f "$scratch/heap-linked.o"
        # shellcheck disable=SC2086
        if ! "$ld" --nostdlib $exports -o "$scratch/heap-linked.o" "$scratch/pair.o" "$scratch/count.o" \
            "$scratch/heap.o" 2> "$scratch/err" || ! symbols_of "$scratch/heap-linked.o"; then
            fail "heap pages $exports" "the link failed: $(head -n 1 "$scratch/err")"
            continue
        fi
        expect_names "heap pages $exports" '$2 == "G" && $3 != "UND"' "__cc_entry __cc_heap_pages"
        expect_names "heap pages main $exports" '$2 == "L" && $5 == "main"' "main"
        check_symbol_order "heap pages order $exports"
    done
}

# The same inputs give the same bytes, whatever the objects' paths.
run_determinism_tests() {
    set -- "$scratch/main.o" "$scratch/count.o" "$scratch/table.o"
    "$ld" --nostdlib -o "$scratch/once.o" "$@" 2> /dev/null
    "$ld" --nostdlib -o "$scratch/twice.o" "$@" 2> /dev/null
    mkdir -p "$scratch/elsewhere/deeper"
    cp "$scratch/main.o" "$scratch/elsewhere/deeper/m.o"
    cp "$scratch/count.o" "$scratch/elsewhere/another-name.o"
    cp "$scratch/table.o" "$scratch/elsewhere/t.o"
    (cd "$scratch/elsewhere" && "$ld" --nostdlib -o out.o deeper/m.o another-name.o t.o 2> /dev/null)
    if [ ! -s "$scratch/once.o" ] || ! cmp -s "$scratch/once.o" "$scratch/twice.o"; then
        fail "determinism" "two links of the same objects differ"
    elif ! cmp -s "$scratch/once.o" "$scratch/elsewhere/out.o"; then
        fail "determinism" "the output depends on the objects' paths"
    else
        pass
    fi
}

# expect_failure NAME TEXT ARG...: ld --nostdlib ARG... must exit 1 with TEXT on stderr and write no
# $scratch/out.o.
expect_failure() {
    name=$1
    text=$2
    shift 2
    rm -f "$scratch/out.o"
    status=0
    "$ld" --nostdlib "$@" 2> "$scratch/err" || status=$?
    if [ "$status" -ne 1 ]; then
        fail "$name" "exit status $status, expected 1"
    elif [ -e "$scratch/out.o" ]; then
        fail "$name" "ld wrote an output file"
    elif ! grep -qF -- "$text" "$scratch/err"; then
        fail "$name" "no diagnostic '$text', got: $(head -n 1 "$scratch/err")"
    else
        pass
    fi
}

run_failure_tests() {
    out="$scratch/out.o"
    tl="$root/tests/compiler/programs/units/top_level_b.HC"
    if ! compile "$tl" "$scratch/top.o"; then
        fail "two entries" "top_level_b.HC did not compile: $(head -n 1 "$scratch/err")"
    fi
    head -c 100 "$scratch/main.o" > "$scratch/short.o"
    head -c "$(($(wc -c < "$scratch/main.o") - 40))" "$scratch/main.o" > "$scratch/cut.o"
    cp "$fixtures/main.c" "$scratch/text.o"

    expect_failure "duplicate global" "duplicate symbol 'add' in $scratch/count.o and $scratch/dup.o" \
        -o "$out" "$scratch/main.o" "$scratch/count.o" "$scratch/table.o" "$scratch/dup.o"
    expect_failure "no entry" "no program object, none defines __cc_entry: $scratch/count.o $scratch/table.o" \
        -o "$out" "$scratch/count.o" "$scratch/table.o"
    expect_failure "two entries" "more than one program object defines __cc_entry: $scratch/pair.o $scratch/top.o" \
        -o "$out" "$scratch/pair.o" "$scratch/count.o" "$scratch/top.o"
    expect_failure "header cut short" "$scratch/short.o:" -o "$out" "$scratch/main.o" "$scratch/short.o"
    expect_failure "tables cut short" "$scratch/cut.o:" -o "$out" "$scratch/cut.o" "$scratch/count.o"
    expect_failure "not an object" "$scratch/text.o: not an ELF" -o "$out" "$scratch/text.o"
    expect_failure "missing input" "$scratch/none.o: cannot read" -o "$out" "$scratch/none.o"
    expect_failure "export main" "cannot export 'main'" --export main -o "$out" "$scratch/pair.o" "$scratch/count.o"
    expect_failure "export entry" "cannot export '__cc_entry'" --export __cc_entry -o "$out" "$scratch/pair.o" \
        "$scratch/count.o"
    expect_failure "export unknown" "cannot export 'nothing'" --export nothing -o "$out" "$scratch/pair.o" \
        "$scratch/count.o"
    expect_failure "export static" "cannot export 'step'" --export step -o "$out" "$scratch/pair.o" "$scratch/count.o"
    expect_failure "export data" "cannot export 'ops': it is data, and the loader exports only functions" \
        --export ops -o "$out" "$scratch/main.o" "$scratch/count.o" "$scratch/table.o"
    expect_failure "export long name" \
        "cannot export 'a_name_of_twenty_four_by': longer than the kernel's 23-byte export limit" \
        --export a_name_of_twenty_four_by -o "$out" "$scratch/pair.o" "$scratch/count.o" "$scratch/long.o"
    if "$ld" --nostdlib --export a_name_of_twenty_three_ -o "$out" "$scratch/pair.o" "$scratch/count.o" \
        "$scratch/long.o" 2> "$scratch/err"; then
        pass
    else
        fail "export 23-byte name" "the link failed: $(head -n 1 "$scratch/err")"
    fi
    expect_failure "no output name" "usage" "$scratch/pair.o" "$scratch/count.o"
    expect_failure "no objects" "usage" -o "$out"
    expect_failure "-o without a name" "usage" "$scratch/pair.o" -o
    expect_failure "unknown option" "usage" -x -o "$out" "$scratch/pair.o"
}

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
