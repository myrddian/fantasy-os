<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C calling convention v1

This is the calling convention, frame layout and program memory layout of C and HolyC32 code compiled by `cons32cc` for [native ISA v2](../isa/native-v2.md). Every function the compiler emits, every runtime routine written in C, and every hand-written native routine that calls or is called by compiled code follows it. Stack descriptions list the top item on the right, as in the ISA. Type sizes are those of the [global constraints](../../docs/adr/0010-phase5a-platform-and-compiler.md): `char` and `_Bool` 1 byte, `short` 2, `int`, `long`, enums and pointers 4, and a struct or union is aligned to its largest member and padded to that alignment.

## Values in words

A scalar value travels on the data stack as one 32-bit word. A value of a type narrower than a word is held **canonically**: a `_Bool` is 0 or 1, an unsigned `char` or `short` is zero-extended and a signed one is sign-extended from bit 7 or bit 15. Every producer (a load, a conversion, a call result, an argument) delivers canonical words, so a consumer never re-extends them.

In memory a scalar occupies its own size in bytes, little-endian, and is read with `LOADB`/`LOADBS` (1 byte, unsigned or signed), `LOADH`/`LOADHS` (2 bytes) or `LOAD` (4 bytes), and written with `STOREB`, `STOREH` or `STORE`.

A **record** is a struct or union. A record of size s is carried as `W = ⌈s / 4⌉` words: word k holds bytes 4k to 4k + 3 of the record, little-endian. Bytes past s in the last word are unspecified.

## Calls

### What the caller pushes

The caller pushes, in this order:

1. **The result pointer**, only when the function returns a record: the address of a caller-owned buffer of at least `4W` bytes, aligned to 4, where the callee stores the result.
2. **The arguments, left to right.** Each argument is first converted to its parameter's type, or by the default argument promotions where no parameter declares it (the variadic part, or a call through a type without a prototype). A scalar argument is one canonical word. A record argument is its W words, word 0 first, so the last word of the last argument is on top.
3. **The variadic word count**, only when the called function type is variadic: the number of words that the arguments after the last named parameter occupy, as an unsigned word, even when it is 0.

It then executes `CALL f` for a direct call or pushes the function address and executes `CALLI`. The order in which the function designator and the arguments are evaluated is unspecified, as in C. Calling a variadic function through a type that is not variadic, or with a different number or size of fixed arguments than its definition, is undefined, as in C.

### What the callee leaves

On return the callee has popped every word the caller pushed and pushed its result:

| Return type | Data stack after `RET` |
| --- | --- |
| `void` | nothing |
| a scalar | one canonical word of the return type |
| a record | one word, the result pointer it received, with the result stored there |

The callee stores exactly s bytes of a record result through the result pointer, with the unit copy of [records in memory](#records-in-memory), and writes nothing else through it. A non-void function that ends without `return` returns the word 0 (or the result pointer, unchanged buffer, for a record type). In C that value is undefined except for `main`, whose fall-through returns 0 (C99 5.1.2.2.3).

### What the callee preserves

There are no general registers. A callee must preserve, across the call:

- every data-stack entry below the words the caller pushed for it, and the data stack pointer apart from the net effect in the table above;
- FP, which `ENTER` saves and `LEAVE` restores;
- RSP, which is back at the return address before `RET` pops it;
- DS_BASE, DS_LIMIT, RS_BASE, RS_LIMIT and IE;
- the pair heap cursor, except as a `CONS` intrinsic advances it.

Memory below RSP is not preserved by anyone: an interrupt pushes its return address there at any instruction boundary.

## Frames

Every compiled function is generated with `ENTER m`, `LEAVE` and `RET`, and a frame slot for
each local. By default the compiler then moves word locals onto the data stack and may drop the
frame ([stack-resident locals](#stack-resident-locals)). The rest of this section describes the
frame layout, which the function keeps for every local that stays in the frame. The frame layout of the ISA places the saved FP at FP, the return address at FP + 4, and the m bytes of locals at FP − m through FP − 1.

- **Parameters.** Right after `ENTER`, and after the variadic copy below, the callee pops its arguments into frame slots with `STL`, last word first, then the result pointer, if any, into its own slot. A record parameter's word k lands at slot + 4k, which makes the slot a copy of the record.
- **Locals.** Every automatic object lives in the frame: parameters, block-scope variables, compound literals, the hidden buffers for record results, and compiler temporaries. Each gets a slot of ⌈size / 4⌉ words at a 4-byte-aligned address below FP. `LEAL` gives its real RAM address, so taking the address of any local is valid for the object's lifetime. A narrow scalar occupies the low bytes of its slot and is always accessed through `LEAL` and a narrow load or store.
- **Slot order** is private to the function: callers, debuggers and the runtime may rely only on the saved FP chain at FP and the return address at FP + 4. Code generator v1 assigns slots downward from FP − 4 in the order of the function's locals list, parameters first.
- **The data stack** holds a function's [stack-resident locals](#stack-resident-locals) and its expression temporaries above them. Between statements the function's part holds no temporaries. The opt-in [cached loop local](#cached-loop-locals) is one more word above them in a loop.

### Private frameless leaves

`--compile-all --frameless-leaves` lets a native image omit `ENTER 0` and `LEAVE` for an internal
function with an explicit no-argument prototype and no frame slots. Only generated stack
arithmetic, local branches and ordinary returns qualify. Functions whose emitted instructions access memory, perform a native divide,
call other functions, manipulate native context or contain inline assembly keep their frames.
The runtime, interrupt handlers, public functions and ELF objects use the default layout.

`CALL` and `CALLI` still save the return address, and `RET` restores it. FP still describes the
nearest materialized caller frame while the leaf runs. The debugger tracks the current leaf PC
and can step over its call, while a physical frame walk lists the caller and the outer frames.
Each eligible call uses one fewer return-stack word, which can affect the point at which a deep
call chain exhausts the return stack.

### Inlined private calls

`--compile-all --inline-static-leaves` can substitute the return expression of an internal
function at a direct call in a native image. Eligible functions have an explicit prototype,
zero or one integer parameter, one return of at most 12 integer expression nodes and no local
objects beyond the parameter. An eligible expression uses its parameter exactly once, as its
first value. This preserves the argument's evaluation and conversion on the original caller's
stack. Constants, casts and integer arithmetic qualify. Memory accesses, division, remainder,
calls, native builtins, short-circuit operators and volatile parameters keep the ordinary call.

The compiler still emits the function for indirect callers and address uses. The debugger can
step over calls that remain. It reports inlined instructions at the caller's addresses, without
a call frame for the inlined expression. This option and private frameless leaves can be selected
independently. This leaf option is limited to native images.

### Direct-call inlining

In C and HolyC32, `inline` hints at a profitable expansion and `__noinline` vetoes one.
An evaluated direct call with `__always_inline` must expand or report a diagnostic.
Compatible declarations and the definition share this policy. The definition must be
visible to this compilation, including callees reached through its body, and the call must
have a compatible prototype. The compiler
keeps the out-of-line function and its address. Taking that address is permitted.

`--auto-inline` enables automatic selection in native images and ELF objects on either
lowering path. `--no-auto-inline` disables automatic selection (the default). Source-forced
calls work in both modes. Expanded calls preserve argument evaluation order, conversions,
record copies, static storage and qualified accesses. Each expansion binds new automatic
objects and labels inside the caller's physical activation. Frames and stack traces show
the functions that retain calls. [Selection rules](../../docs/superpowers/specs/2026-12-01-compiler-inlining.md)

### Cached loop locals

`--compile-all --cache-loop-locals` can carry one initialized, word-sized integer local or
parameter beneath a private loop's expression temporaries. The compiler verifies direct control
flow, frame-slot ownership and the temporary depths at joins before using the cache. Loads at
depths zero and one can use `DUP` and `OVER`. Deeper loads still use `LDL`. Each supported
update keeps its original `STL` to the frame slot, so the frame value is coherent after the
write. The loop's false condition and its `break` statements go through a `DROP` cleanup.
A `continue` leaves the cache live.

The mode uses at most one extra data-stack word above the ordinary compiled depth in an active
region. Trap reason 2 can occur earlier where that word exhausts the data stack. Interrupt
and task-switch code that preserves the logical data stack preserves the cache with it. A
debugger can read the frame slot after the source write completes. Programs in this mode
require that the debugger leave DSP and the live cache's frame slot alone until cleanup.

Pointers without declared-object provenance, escaping candidate addresses, volatile accesses,
unmodelled control transfers, native intrinsics, context observers and calls inside a candidate
region prevent caching. Generated code uses the normal convention for declined loops, default
builds, public functions, runtime functions, interrupt handlers and ELF objects.

### Stack-resident locals

By default ([ADR 0034](../../docs/adr/0034-stack-resident-locals.md)), after a function is
generated the compiler moves up to 12 of its word locals onto the data stack: parameters,
locals of 4 bytes without volatile storage, and a record result's pointer, when every access is
an `LDL` or `STL` of the whole slot. A local whose address is taken stays in the frame.
`--no-stack-locals` turns the pass off.

- **Layout.** Bottom-up, the function's part of the data stack holds the kept parameters where
  the caller pushed them, then the other moved locals, then the expression temporaries. The kept
  parameters are a run from the first parameter, or the result pointer, upwards. The first that
  stays in the frame, and every one after it, is popped into the frame by the prologue as usual.
- **Access.** A local at depth n is read with `PICK n`, `DUP` or `OVER` and written with `PUT n`.
  Every depth is 62 or less, the near form of [ADR 0033](../../docs/adr/0033-stack-exchange.md).
  The compiler checks the depth of the temporaries at every instruction and join.
- **Return.** The result, if any, is stored over the bottom word with `PUT`, and the other
  words are dropped before `RET`. So the callee leaves the stack as the table in
  [what the callee leaves](#what-the-callee-leaves) says.
- **Frame.** A function with no frame access left has no `ENTER` or `LEAVE`. FP then still
  holds its caller's frame, so an FP walk skips the function's caller. The return stack still
  holds every return address, and the kernel's crash backtrace and the debugger scan it.
  With `--frames`, each emitted function keeps `ENTER` and `LEAVE` for frame-pointer backtraces.
  In C and HolyC32 this option also defines `__CONS32_FRAMES__` as 1, including in `-E` output.
  The macro is undefined otherwise. Both compiler paths can still place locals on the data stack.
  An otherwise unused frame requires one saved FP and zero local bytes. This switch takes precedence over
  `--frameless-leaves`. Inlined calls share the caller's frame.
- **SSA placement.** The default SSA backend can also place temporary values and block parameters
  in these words. It reconciles stack positions on incoming edges. Live slots can span calls,
  and eligible dead slots are dropped before a call. A function that exceeds placement limits
  uses RAM frame homes or falls back to the normal backend. Callers use the same argument
  and return layout across these boundaries. See [ADR 0036](../../docs/adr/0036-ssa-optimiser.md).
- **Device registers.** A plain volatile access to a device register moves nothing and reorders
  nothing, so it stays exact, but a function with parameters then ends in `DROP`s, which a
  [strict device leaf](kernel-v4.md#strict-device-leaf) refuses.
- **Interrupts and tasks** see ordinary data-stack words, which they already preserve. Trap
  reason 2 can come earlier, since the locals of every active function take data-stack words
  instead of return-stack words.
- **Not moved.** Functions with inline assembly, `__builtin_mmio_*` accesses, context reads or
  writes of codes 0–6, `SPILL`, context switches, variadic functions, interrupt handlers and anything the
  check cannot follow keep all their locals in the frame. So do builds with `--cache-loop-locals`
  or `--verify-loop-stacks`.

The convention between caller and callee is unchanged, so objects compiled with and without the
pass link and call each other freely.

### Value reuse

By default ([ADR 0035](../../docs/adr/0035-value-model.md)), in a function the stack-locals pass
rewrites, a value loaded or an address or result computed again in a straight line is taken from
the stack instead: the first copy is kept in a compiler temporary, one more stack-resident slot,
and each later copy becomes a `PICK` of it. `--no-load-reuse` turns this off, and
`--no-stack-locals` turns it off with the pass.

- **Which reads stay.** Every read of a `volatile`, `__shared` or `__device` object
  ([source tags](../lang/c-builtins-v1.md#source-tags)) is a bus access in program order, and no
  access is ever moved, merged or dropped. A read of an untagged object may be served from an
  earlier read of the same bytes when nothing in between may have written them.
- **What ends a held value.** A label (every join and loop head), a store that may overlap it (a
  store to the same object's bytes, through a pointer the compiler cannot place, or to a local
  whose address is formed), a call or `CALLI`, any native operation with an effect (`EI`, `DI`,
  block operations, context access), an `asm` block's access, and any fresh or device access.
- **Objects.** An address formed from a symbol is assumed to stay inside that symbol's object,
  and one formed from a frame offset inside the frame, as C 6.5.6 requires. Code that indexes from
  one object into another may read a stale value.
- **Budget.** Temporaries share the 12 slots and the depth limit of 62 with the locals. A
  temporary the pass would leave in the frame is not made.

Data that an interrupt handler, another task or the host writes behind the code's back must be
tagged, or the code may not see the change.

### Records in memory

A record is copied in units of its alignment, capped at 4: words for an alignment of 4, otherwise bytes. Copies of at most 8 units are unrolled. Longer ones call the internal helpers below. To push a record argument the caller needs its words. When the record's alignment is below 4 it is first copied into a word-aligned temporary in the caller's frame, so that no word access is misaligned or reads outside the frame.

## Variadic functions

A variadic function `f(a, b, ...)` finds the variadic word count W on top of the stack and the W variadic words beneath it. Its prologue, after `ENTER m`:

1. pops W into a frame slot;
2. computes `R = RSP − 4W` (`RDCTX 1`). W is a compile-time constant of the call site and the variadic words came off the 1 MiB data stack, so 4W is below 2^20 and RSP − 4W, with RSP at least `00F00000`, cannot wrap. If R is below RS_LIMIT (`RDCTX 4`, unsigned) it executes `ENTER 0xFFFFFFFC`, which always traps with reason 4 and changes nothing, so a variadic call that cannot fit is a return stack overflow like any other;
3. otherwise stores R as the **variadic base** in a frame slot and writes RSP ← R (`WRCTX 1`). The 4W bytes from R up to the old RSP now extend the frame. `LEAVE` sets RSP ← FP and so releases them;
4. pops the variadic words into that area: the first variadic word at R, word i at R + 4i;
5. then pops the named parameters as any function does.

This is the only write of RSP outside the kernel, and [native ISA v2](../isa/native-v2.md#context-registers) records it as the one sanctioned exception. It only moves RSP down inside the running task's return stack, and an interrupt taken between any two of these instructions pushes and pops its return address below the current RSP, so the sequence is interrupt-safe.

`va_list` is `char *`. The operations walk the frame copy:

| Operation | Effect |
| --- | --- |
| `va_start(ap, last)` | ap ← the variadic base |
| `va_arg(ap, T)`, T scalar | reads the word at ap, converts it to T, ap ← ap + 4 |
| `va_arg(ap, T)`, T a record | the result is the record at ap (a frame address), ap ← ap + 4⌈sizeof(T) / 4⌉ |
| `va_end(ap)` | nothing |
| `va_copy(d, s)` | d ← s |

Reading past the W words is undefined, as in C. A `va_list` stays valid only while the function that called `va_start` is active.

## Interrupt handlers

A HolyC32 `interrupt U0 Name() { … }` ([HolyC32](../lang/holyc32-v1.md#interrupt-handlers)) is entered by vector 6, which has pushed the interrupted NPC to the return stack and cleared IE. It runs on the interrupted task's data and return stacks.

- A C function declared with [`__interrupt`](../lang/c-builtins-v1.md#interrupt-handlers) is the same kind of handler with the same code.
- It is compiled as `ENTER m`, the body, `LEAVE`, `IRET`. It takes no parameters, pushes no count word and returns no value. `return;` inside it jumps to that epilogue.
- It saves nothing beyond what `IRET` restores. No registers exist, the interrupted code's FP is saved and restored by `ENTER` and `LEAVE`, and the interrupted code's data-stack temporaries stay below the handler's, which are balanced at every statement boundary, so the handler leaves the data stack exactly as it found it.
- It may call compiled functions, which follow this convention as usual. It must acknowledge its source at the interrupt controller and may `EI` to allow nesting.
- Its address is installed with `SETIVEC` (`SetInterruptHandler`, or `__builtin_setivec` in C). It is never at address 0, because the startup code occupies address 0.

## Program memory layout

The image is a C32N v2 image, v3 with `--isa=3` or v4 with `--isa=4`. Its words load at address 0 and execution enters at address 0. The table is the v2 and v3 layout. The v4 layout follows it.

| Addresses | Contents |
| --- | --- |
| 0 | the startup code |
| next | the code of every defined function, in order of first declaration, then the compiler's internal helpers |
| next | initialized static data, each object aligned to 4, in order of first declaration |
| image end | BSS: static objects without an initializer, each aligned to 4. Not part of the image |
| BSS end, rounded up to 8 | the heap start. The heap grows up to `00BFFFFF` |
| `00C00000–00DFFFFF` | pair heap |
| `00E00000–00EFFFFF` | data stack |
| `00F00000–00FFFFFF` | return and frame stack |

A v4 image has the [native ISA v4 layout](../isa/native-v4.md#memory-layout), where `T` is the RAM size:

| Addresses | Contents |
| --- | --- |
| 0 to BSS end | as in the table above |
| BSS end, rounded up to 8 | the heap start. The heap grows up to `T − 200001h`, below DS_LIMIT |
| `T − 200000h` to `T − 100001h` | data stack |
| `T − 100000h` to `T − 1` | return and frame stack |

A v4 image has no pair heap. On 16 MiB its heap runs to `00DFFFFF`, 2 MiB further than the v2 heap.

The loader clears all RAM outside the image, so BSS starts out zero. The startup code nevertheless owns clearing it, so that a restart without a reload works. Image, BSS and heap start must end at or below `00C00000`, otherwise the compiler reports that the program does not fit. This limit holds for v4 too, because the compiler cannot know the board's RAM. The loader checks a v4 image against `T − 200000h`.

### Symbols

- An object or function with external linkage has its C name as its assembly label.
- Internal objects, block statics, string literals, compound literals and internal labels get names that begin with `__`, which C reserves for the implementation.
- A program may declare `extern char __bss_start[], __bss_end[], __heap_start[];`. These names are defined by the layout: the start of BSS (the image end), its end and the heap start.

### Startup

The code at address 0 is `CALL _start`, then `HALT`, so the value `_start` returns is the halt TOS. A relocatable object built with `-c` has neither: its entry is `__cc_entry` ([ELF objects v1](elf-v1.md#entry)). `_start` is the C function in `compiler/runtime/start.c`, which the compiler links into every program (a program that has no `_start`, such as one built without the runtime, halts with 0). With [`-nostart`](../lang/c-builtins-v1.md#target-options) the compiler leaves start.c out and the program must define `_start` itself, or the compile fails. start.c's `_start` does the following in order:

1. clears BSS, from `__bss_start` to `__bss_end`
2. gives the allocator the heap from `__heap_start` up to `00C00000`, or for a v4 image up to DS_LIMIT as reset left it, `T − 200000h`, which it reads with [`__builtin_rdctx(2)`](../lang/c-builtins-v1.md#context-registers)
3. selects text mode and clears the console
4. calls `__cc_toplevel()`, which runs every file's top-level statements in the order the files were given
5. returns `__cc_main()`

Three routines have no C source because the code generator supplies them. start.c declares them, and the code generator defines each one that is used and not defined by the program:

| Routine | Effect |
| --- | --- |
| `void __cc_toplevel(void)` | runs the top-level statements: a `CALL` of each HolyC32 file's top-level routine in command-line order, then `RET` ([HolyC32](../lang/holyc32-v1.md#top-level-statements-and-program-start)). It is just `RET` for C. A program that defines it replaces it |
| `int __cc_main(void)` | pushes `LIT 0` per parameter of `main` (argc 0, argv NULL), calls it, and returns its result. A void `main` gives 0, and a program with no `main` gives 0 |
| `void __cc_halt(unsigned)` | `HALT`: the argument is TOS. `abort` uses it with `0xDEADBEEF` and `exit(n)` with `n`. The return stack stays as it was |

The runtime functions (`string.h`, `stdlib.h`, `Print` and the `cons32_` functions) are strong symbols in the same program. A program function with one of their names is a redefinition error, reported at the program's definition as "redefinition of 'name' (also defined by the runtime)". The compiler marks the runtime's source files itself when it adds them after the user's files, so the error does not depend on any path: a user directory named `runtime` is not special, and a runtime found through `CONS32_RUNTIME` in a directory of any name is still the runtime. `free` and `realloc` do not detect a bad or repeated pointer: that is undefined behavior.

### Compiler-internal helpers

The code generator may append these routines. They are not C functions: they normally use no frame and touch only the data stack, so they may be called from anywhere, interrupt handlers included.

| Label | Data stack | Effect |
| --- | --- | --- |
| `__cc_copy4` | dst src n → dst | copies n bytes, n a multiple of 4, as words, from the highest word down |
| `__cc_copy1` | dst src n → dst | copies n bytes as bytes, from the highest byte down |
| `__cc_zero4` | dst n → — | clears n bytes, n a multiple of 4, as words |

## Assembly output

`cons32cc -S` writes native assembly that `cons32-native asm` assembles to the same bytes as the image: `.version 2`, or `.version 3` with `--isa=3` and `.version 4` with `--isa=4`, one instruction per line, labels for functions, objects and branch targets, and `.word` for data. A data word or operand that refers to an address outside the image (BSS) or to an address plus a nonzero offset is written as a number, with the symbol in a comment.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
