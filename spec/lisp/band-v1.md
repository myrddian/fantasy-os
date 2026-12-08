<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Lisp band v1

This page records the word-encoded v1 format. Packed v6 uses
[Lisp band and module v2](../abi/packed-native-v6.md#lisp-modules-and-disk).

A band stores a quiescent Lisp world on the guest disk. A band restores Lisp values and
compiled definitions at new addresses, then resolves and calls its session entry. The kernel
stacks, live process state, open resources, console, peripherals and native machine state are
created through ordinary boot. This format is separate from machine snapshots.
[ADR 0018](../../docs/adr/0018-lisp-world.md) · [Lisp language v1](../lang/lisp-v1.md)

## Encoding

All numeric fields are little-endian u32 unless described as bytes. Records start at a four-byte
boundary. Byte strings are UTF-8 where named as text, with zero padding to the next word.
Widths, counts, payload boundaries and arithmetic are checked before use. Refuse unsupported
versions, inconsistent record lengths, stray bytes, nonzero padding and invalid references.

| Header word | Value |
| --- | --- |
| 0 | ASCII `C32L` |
| 1 | Format version 1 |
| 2 | Required native ISA version 5 |
| 3 | Save generation, nonzero |
| 4 | Bytes between the header and footer |
| 5 | Object record count |
| 6 | Native module count |
| 7 | Reserved, zero |

The payload starts with four portable values in order. They name the vector of user interned
symbols, the vector of keyword symbols, the session-entry symbol, and the compiler-entry symbol.
Object records and native module records follow. The footer has the CRC-32/ISO-HDLC of header
and payload, then the ASCII word `ENDL`. The reader requires exact file size. A checksum checks
accidental corruption. Executable bands are trusted inputs from the guest build.

A portable value is a pair of words `(encoding, value)`. Encoding 0 carries a raw fixnum or a
valid immediate. The unbound marker is allowed in binding fields and as the code descriptor's
required-only parameter sentinel. Encoding 1 carries a
nonzero object ID. Store neither tagged heap addresses nor raw code pointers. Object IDs
are assigned before encoding outgoing references, so sharing and cycles are represented exactly.

## Object records

Each record begins with object ID, kind and payload byte count. IDs are contiguous from one
in file order. Fields marked as references below are portable values. Scalar fields carry
numbers, flags or IDs as specified. The kind numbers match the runtime header kinds where
present. The cons uses ID kind 0 and has no runtime header.

| Kind | Payload |
| --- | --- |
| 0 Cons | `car` and `cdr` references |
| 1 Symbol | Name reference, namespace ID, value, function, macro and property-list references, semantic flags |
| 2 String | Scalar count then valid Unicode scalar words |
| 3 Vector | Length then element references |
| 4 Byte vector | Length then bytes with zero padding |
| 5 Closure | Callable descriptor reference, capture count then capture references |
| 6 Cell | Stored value reference |
| 7 Struct descriptor | Name, slot-name and constructor-default vector references |
| 8 Struct instance | Descriptor reference, field count and field references |
| 9 Hash table | Test ID (`0` EQ, `1` EQL, `2` EQUAL), entry count, then key and value references in insertion order |
| 10 Fixed point | Signed 16.16 raw word |
| 11 Code descriptor | Module ID, first entry index, entry count, argument slots, total frame slots, native capture cell count, then references for constants, parameter list or unbound, and native template vector or NIL |
| 12 Condition | Kind symbol, report string and field vector references, with NIL for no fields |
| 17 Built-in function | Built-in name symbol reference |
| 18 Method dispatch | Reference to the proper list of descriptor and function pairs, with NIL for the fallback descriptor |

Symbol namespace IDs are 0 uninterned, 1 user and 2 keyword. The root vectors list interned
heap symbols once in ascending order of their scalar names. `NIL` and `T` retain their immediate
encoding and are implicit user-package entries. Reject duplicate names in one namespace,
an incorrectly typed root or field, and an unbound constant. Preserve semantic flags and use
only bits defined by the runtime's Lisp ABI. The special flag is bit zero. Built-in lookup
caches are rebuilt. Rebuild hash buckets from saved entries. Native closure captures hold
the descriptor's required capture cells, then an optional interpreted lexical environment.
Method dispatch closures carry no captures. Refuse a world if its graph reaches an
interpreted callable, live process, logical frame, control record, foreign handle or other
transient kind from the four roots.

## Native modules and the compiler rebuild artifact

A band module record begins with module ID and byte count, followed by one canonical C32M v1
module. Module IDs are contiguous from one and selected independently from object IDs. A module
contains an eight-word header in order: ASCII `C32M`, version 1, required ISA, native word count,
entry count, relocation count, literal count and literal payload bytes. Body order is native
words, entry offsets in bytes from native word zero, relocation records, then the literal
records. Native instruction words and immediates use the selected ISA.

Each relocation is three words: destination native-word index, kind and target. Destinations
are sorted and unique. A relocated operand word is zero in the file. A relocation targets an
operand word within the module. The kinds are:

- 0, a byte offset of an instruction in the same module. The patched word is that address.
- 1, a zero-based literal-vector index. The patched word is the tagged value of that literal.
- 2, an ordinal in the versioned runtime bridge table. The patched word is its native address.

The [native compiler ABI](compiler-v1.md#entries-and-frame-slots) defines framed and tail entries.
The loader accepts both shapes. Runtimes that predate tail entries reject modules that use them.

The literal payload starts with `literal count` portable values, then a u32 local object count,
then that many object records. Its references use its own object-ID space. Compile-time literal
graphs use cons, string, simple vector, byte vector and fixed point records. Kind 16 is a symbol
name record in this section only. Its fields are namespace ID (1 or 2), UTF-8 byte count and name
bytes, padded to a word. It resolves through interning and therefore follows the world's current
binding. Canonical module emission visits source definitions, literals and fixups in reproducible
order. Compilation flags and source manifests are held fixed for B1/B2 comparison.

A band's code descriptor supplies the saved tagged constants corresponding to the module's
literal-vector slots. All descriptors that name the same module must refer to the same constants
vector, and its length must equal the module's literal count. This preserves identity with
objects elsewhere in the world. Closures share the descriptor and may have different captures.
Loading a compiler artifact directly uses the module's local literals. Loading its code from a
band patches through the saved descriptor's
constant vector. A closure selects entries in the range named by its descriptor. Validate code
and entry/operand boundaries, runtime helper IDs, relocation results and all referenced types
before making code callable. Field indices and numeric literals are word values. Code placement
addresses are derived only during load. Compiler artifacts carry their declaration list in the final literal and use the
[native compiler ABI bridge ordinals](compiler-v1.md#runtime-bridge-ordinals).

## Save and load

The guest keeps `/SYS/LISP/WORLD.A` and `/SYS/LISP/WORLD.B`. Each file is a complete band. At
startup validate both slots and select the valid slot with the largest generation, preferring A
for equal generations. Diagnose a rejected slot. If neither can be loaded, start the source
bootstrap. Saving writes the other slot with the successor generation. Refuse overflow and
report insufficient disk space. Write the header and payload in checked calls, append the footer
last and read back the resulting file before reporting success. Keep the previous slot in place.
A source-booted session verifies existing candidates through full decoding and relocation before
choosing which slot to keep. If an existing envelope is valid and no candidate can be verified,
the save fails without changing either slot.
The shadow slot protects against incomplete band output when the previous file remains readable.
FAT or physical medium failures can still affect both files.

Save requires a quiescent top level with no active background processes or unsaveable resources.
Enumerate roots and assign object and module IDs using deterministic traversal. Restore checks
the header, lengths, checksum, record types, references, code and relocations. Allocate candidate
objects and fix references in separate passes before entering the world. If a candidate fails,
release its page runs and try the previous slot. A successful warm boot performs no Lisp
compilation. The session entry receives freshly initialized logical execution state.

At the REPL, enter `:save WORLD-ENTRY` with a native function that accepts zero arguments.
The ordinary `run lisp` launch and a disk configured with `SESSION=/BIN/LISP` check for a saved
world before loading any compiler sources. A warm boot calls the entry before showing the REPL.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
