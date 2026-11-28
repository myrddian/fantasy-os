# Phase 5e native compiler interface

The Lisp compiler's input is an ordered list of source forms. The compiler expands forms,
assigns lexical slots, lowers calls and branches to continuation entries, and chooses the native
instructions and typed relocations. Word indexes are internal to this compiler representation.
Guest C assigns packed byte offsets, shortens in-range branches, validates and installs the
result, and provides the runtime entry bridges below. The module format is
[C32M v2](../abi/packed-native-v6.md#lisp-modules-and-disk).

## Entries and frame slots

A called entry accepts pointers to the world, process, and current logical frame, in that order
under the [C calling ABI](../abi/c-calling-v1.md). The entry prologue uses `ENTER 12` then
`STL -12`, `STL -8`, and `STL -4` to consume the three arguments. It ends with `LEAVE` and `RET`
and yields a raw action word. The return values of `next`, `call`, and `return` below are 0, 1,
and 2 respectively; an invalid request reports an error and returns 5.

Captures occupy the first slots. Parameter slots follow in source order, including supplied-p
variables. Other slots hold lexical bindings, temporary results, a call's arguments in a consecutive
range, and the eventual return value.
Slot indices and continuation indices are untagged. Slot contents are tagged roots. A continuation
index is relative to the first entry of that function. A call stages its result slot and resume
entry, returns to the dispatcher, and evaluates the callee in a distinct logical frame. Named
calls resolve the symbol's function cell at that point. Thus guest Lisp call depth accumulates
logical frames, while a native entry and its bridge use the kernel stack only during that entry.

## Runtime bridge ordinals

For a kind 2 relocation, the operand is the address of the ordinal's bridge. An entry calls the
bridge with `LIT address` and `CALLI`. Bridges use the C calling ABI and consume all their inputs.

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
The explicit `--seed` command starts the bootstrap interpreter. In the native session,
`:compile /path.lsp` stages and installs a definition file and `:load /path.lsp` reads and
evaluates each top-level form using the published compiler for definitions.
