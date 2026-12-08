<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 5e native compiler interface

The Lisp compiler's input is an ordered list of source forms. The compiler expands forms,
assigns lexical slots, lowers calls and branches to continuation entries, and chooses the native
instructions and typed relocations. Word indexes are internal to this compiler representation.
Guest C assigns packed byte offsets, shortens in-range branches, validates and installs the
result, and provides the runtime entry bridges below. The module format is
[C32M v2](../abi/packed-native-v6.md#lisp-modules-and-disk).

### Editor diagnostics

An embedding can ask the reader to record source positions for cons cells while reading a
draft. Each list element has its own cell, including repeated uses of the same symbol.
The reader also reports the start of the innermost failed read. Compiler checks can pass the
offending source cell to the diagnostic primitives. Before a condition unwinds, the editor
can resolve that cell or a containing source expression in the logical compiler call stack.
For excess operands the first extra operand is the error site. A generated form can point
back to the macro call that produced it. Position data lives only for the compilation.

## Entries and frame slots

A called entry accepts pointers to the world, process, and current logical frame, in that order
under the [C calling ABI](../abi/c-calling-v1.md). A framed entry uses `ENTER 12` then
`STL -12`, `STL -8`, and `STL -4` to consume the three arguments. It ends with `LEAVE` and `RET`.
A tail entry stages its extra arguments with `LIT` and transfers to one bridge with `JMP`.
The bridge consumes the inherited arguments and returns directly to the dispatcher. Stage-call
entries pass all three incoming pointers. Other tail entries start with `SWAP` and `DROP` to
discard process and retain world and frame. The return values of `next`, `call`, and `return`
below are 0, 1, and 2 respectively. An invalid request reports an error and returns 5.

Captures occupy the first slots. Parameter slots follow in source order, including supplied-p
variables. Other slots hold lexical bindings, temporary results, a call's arguments in a consecutive
range, and the eventual return value.
Slot indices and continuation indices are untagged. Slot contents are tagged roots. A continuation
index is relative to the first entry of that function. A call stages its result slot and resume
entry, returns to the dispatcher, and evaluates the callee in a distinct logical frame. Named
calls resolve the symbol's function cell at that point. Thus guest Lisp call depth accumulates
logical frames, while a native entry and its bridge use the kernel stack only during that entry.
If the dispatcher finds a native closure with fixed arity matching the supplied arguments, it
copies the values into the callee's new logical frame. Selected current builtins can consume their arguments directly from the rooted caller slots.
Interpreted calls, other primitives, methods,
extended lambda lists and arity errors follow the normal apply path.

## Runtime bridge ordinals

For a kind 2 relocation, the operand is the address of the ordinal's bridge. An entry calls the
bridge with `LIT address` and `CALLI`, or transfers to it with a tail entry's `JMP`. Bridges use
the C calling ABI and consume all their inputs. Both bridge address forms use a long instruction
with a kind 2 relocation at its operand byte offset. Only ordinals 2, 3, 4, and 20 through 26 are
valid `JMP` destinations. Ordinals 20 through 26 are exclusive to tail entries. A tail entry
must supply the exact number of `LIT` arguments for its bridge using short or long encodings.
Neither short nor long framed branches can target a tail entry's instructions.

| Ordinal | Bridge | Inputs after world | Result |
| --- | --- | --- | --- |
| 0 | Read slot | frame, slot | Tagged value |
| 1 | Write slot | frame, slot, tagged value | Void |
| 2 | Continue | frame, continuation | Raw action |
| 3 | Stage call | process, frame, function slot, first argument slot, argument count, result slot, resume continuation | Raw action |
| 4 | Return value | frame, value slot | Raw action |
| 5 | Read global | frame, tagged symbol | Tagged value |
| 6 | Write global | frame, tagged symbol, value slot | Void |
| 7 | Capture function | frame, tagged symbol | Current tagged function object |
| 8 | Collect values | frame, result slot | Proper list of the slot's values |
| 9 | Read lexical | frame, slot | Tagged slot value, dereferencing a capture cell |
| 10 | Write lexical | frame, destination slot, source slot | Void |
| 11 | Create closure | frame, template index, tagged list of capture slots | Tagged closure |
| 12 | Keep primary | frame | Void |
| 13 | Read special | frame, tagged symbol | Tagged value |
| 14 | Assign special | frame, tagged symbol, value slot | Void |
| 15 | Bind special | frame, tagged symbol, value slot | Void |
| 16 | Save special bindings | frame, destination slot | Void |
| 17 | Restore special bindings | frame, source slot | Void |
| 18 | Enter function block | frame, key slot | Unique tagged activation key |
| 19 | Advance list iteration | frame, cursor slot, remaining count slot, element slot | T for a body iteration, NIL at the end |
| 20 | Store and continue | frame, destination slot, tagged value, continuation | Raw action |
| 21 | Copy lexical and continue | frame, source slot, destination slot, continuation | Raw action |
| 22 | Stage named call | process, frame, function slot, tagged symbol, first argument slot, argument count, result slot, resume continuation | Raw action |
| 23 | Prepare two arguments | frame, first destination slot, source flags, first source, second source, resume continuation | Raw action |
| 24, 25 | Guarded CAR, CDR | Same inputs as ordinal 22 | Raw action |
| 26 | Guarded predicate | frame, tagged symbol, first of two argument slots, true continuation, false continuation, fallback continuation | Raw action |

Store and copy use the same write barrier and multiple-value handling as Write slot. Copy lexical
dereferences a captured cell before writing the destination.
The named-call bridge stores the symbol and stages the call in one continuation. It runs after
argument evaluation. Symbol resolution still uses the current binding when the call transfers.

A compiled global single-argument CAR or CDR may end its tail block with a matching
two-instruction read subroutine, `CAR; RET` or `CDR; RET`, immediately after the jump.
Only its matching bridge can invoke it. The loader checks the opcode, return and range
and rejects branches into this block. The bridge recognizes NIL, checks the current builtin
binding, live allocation and active hardware arena before calling the subroutine.
Other values or bindings use the ordinary call path.

A two-argument EQ, =, <, <=, > or >= in an IF test or a COND clause with a body may use
bridge 26. The compiler evaluates both arguments once, left to right. The bridge checks the
current function cell and resolved builtin identity after the second argument. EQ compares
identity, and numeric predicates compare two signed tagged fixnums. Cold bindings and
ineligible inputs resume at an ordinary named call with the same rooted arguments. Predicate
values used as data, test-only COND clauses and locally shadowed names retain their value
semantics. Older modules keep their existing entry shapes and ordinals.

The compiler may prepare two adjacent literal or lexical arguments in one continuation. Bits 0
and 1 of the source flags select a lexical read for the corresponding source. Clear bits select
tagged literals. The bridge reads and stores each argument in left-to-right order and applies the
same capture and write-barrier rules as the individual entries. Argument evaluation that would
run a call, macro expansion, or global or special lookup keeps its separate continuation.

## Compiler artifact declarations

The final literal in a compiler-built C32M module is its declaration list. Each declaration
starts with a key, first entry, entry count, parameter slot count and total frame slot count.
An optional definition kind, lambda list and capture slot count follow. Numbers are nonnegative
fixnums. Ordinary global functions use an interned symbol key and kind 0, which is implicit.
Kind 1 publishes a macro. Kind 2 has a NIL key and produces an unpublished anonymous closure.
Kind 3 has a dense zero-based template key. Its lambda-list field may instead hold T when
all parameters are positional and required. Fixed-arity functions can omit the lambda list.
The declaration list covers every entry in order. There must be at least one entry per
definition, and enough slots for captures, parameters and a result.

The loader validates all code boundaries, fixups, literals and declarations before storing
any public binding. Names in call positions remain late bound. The compiler allocates an
immutable descriptor per definition and shares each captured variable's cell among dependent
closures. Replacing a publication only changes the appropriate symbol cell. An existing
activation and a captured function continue through their earlier descriptors.

Form lowering is concentrated in `%CC-CORE-EXPR`. It receives the expanded form, lexical
environment, destination slot, and next continuation, and returns the entry ordinal where
evaluation of the form begins. Lowering for control transfers and special bindings shares
the continuation and tagged result conventions. Nonlocal exits and cleanup requests run through the logical dispatcher.

On the guest, `run lisp --bootstrap` reads the compiler and its control lowering source,
emits B1, runs it to emit B2, compares the canonical bytes, and installs B2 at a different
code placement. The guest writes `/LISP/COMP.B1` and `/LISP/COMP.B2`. Cold startup first
loads the prelude into the seed interpreter for macro expansion, then replaces those
definitions with the compiled prelude. Subsequent cold starts can load the cached modules.
Image creation runs the seed evaluator and linker-independent C32M encoder on
the host with the current compiler sources. The standard image installs the
result under `/LISP/COMP.B2` together with `/LISP/PRE.B2` and `/LISP/COND.B2`.
The guest validates, relocates and publishes those modules at startup. The
explicit guest self-rebuild still runs both passes independently.

The explicit `--seed` command starts the bootstrap interpreter. In the native session,
`:compile /path.lsp` stages and installs a definition file and `:load /path.lsp` reads and
evaluates each top-level form using the published compiler for definitions.

## Compiled programs

`run lisp SOURCE [ARG...]` and `run FILE.LSP [ARG...]` use the compiler to build a complete
native C32M program before calling its entry. The compiler wraps top-level forms in an entry
function and stages direct macro and special declarations for expansion. Runtime definitions
are published when their forms execute. A failed compilation does not run the entry. The
explicit `--batch` workbench mode continues to evaluate forms in sequence and report the first
failure and its source location.

The guest keeps an expendable program cache under `/LISP/RUN`. A cache slot is selected by the
ASCII case-folded absolute source path. A record contains eight little-endian u32 words followed
by the C32M module. The words are the magic `C32P`, version 1, the source FAT stamp, the FAT stamps
of `COMP.B2`, `PRE.B2` and `COND.B2`, the module byte count, and an FNV-1a checksum of the module
bytes. A mismatched version, invalid record or unsupported module triggers recompilation. The
guest writes the complete record through the filesystem. If the cache cannot be written, the
freshly compiled module still runs.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
