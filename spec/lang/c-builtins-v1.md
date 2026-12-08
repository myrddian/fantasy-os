<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 C builtins v1

The kernel is written in C ([ADR 0011](../../docs/adr/0011-phase5c-kernel.md#goals)), and it needs a few machine operations that C cannot express: interrupt control, interrupt handlers, the trap handler and the task switch. `cons32cc` provides them as builtins with names that C reserves for the implementation, `__builtin_…` and `__interrupt`. A call of a builtin is an ordinary C function call and `__interrupt` is a declaration specifier, so C mode gains no new syntax and no HolyC32 construct enters it ([ADR 0010](../../docs/adr/0010-phase5a-platform-and-compiler.md), [HolyC32 C mode](holyc32-v1.md#c-mode)). Every builtin is accepted in both dialects with the same meaning.

A builtin name is recognized when it is followed by `(` and no declaration of that name is visible. A visible declaration of the same name wins, as for the [HolyC32 intrinsics](holyc32-v1.md#reserved-words). Arguments are converted to the parameter types as by assignment. No builtin is a constant expression, and none has an address.

| Builtin | Needs | Code |
| --- | --- | --- |
| `void __builtin_ei(void)` | | `EI` |
| `void __builtin_di(void)` | | `DI` |
| `void __builtin_setivec(void (*handler)(void))` | | `LIT handler; SETIVEC` |
| `void __builtin_settvec(uint32_t *frame, void (*handler)(void))` | `--isa=3` | frame, handler, `SETTVEC` |
| `void __builtin_switch_context(uint32_t *save, uint32_t *load)` | | [the switch sequence](#context-switch) |
| `uint32_t __builtin_rdctx(int code)` | | `RDCTX code` |
| `void __builtin_waitirq(void)` | v6 with interrupt wait | `WAITIRQ` |
| `void __builtin_wrctx(int code, uint32_t value)` | `--isa=5.1` | value, `WRCTX code` |
| `uint32_t __builtin_stackroom(void)` | v6 with Lisp assists | `STACKROOM` |
| `uint32_t __builtin_livepair(const uint32_t *bitmap, uint32_t used, uint32_t offset)` | v6 with Lisp assists | bitmap, used, offset, `LIVEPAIR` |
| `void __builtin_pairset(uint32_t *tuple)` | `--isa=5` | tuple, `PAIRSET` |
| `void __builtin_switch_context_v5(uint32_t *save, uint32_t *load)` | `--isa=5` | [the v5 switch](#context-switch-v5) |
| `void __builtin_switch_context_v5_1(uint32_t *save, uint32_t *load)` | `--isa=5.1` | [the v5.1 switch](#context-switch-v51) |
| `uint32_t __builtin_movew(volatile uint32_t *dst, const volatile uint32_t *src, uint32_t n)` | `--isa=5.1` | `MOVEW` |
| `uint32_t __builtin_moveb(volatile uint8_t *dst, const volatile uint8_t *src, uint32_t n)` | `--isa=5.1` | `MOVEB` |
| `uint32_t __builtin_fillw(volatile uint32_t *dst, uint32_t value, uint32_t n)` | `--isa=5.1` | `FILLW` |
| `uint32_t __builtin_fillb(volatile uint8_t *dst, uint32_t value, uint32_t n)` | `--isa=5.1` | `FILLB` |
| `uint32_t __builtin_outw(volatile uint32_t *port, const uint32_t *src, uint32_t n)` | `--isa=5.1` | `OUTW` |
| `uint32_t __builtin_mover(void *desc)` | v6 | [`MOVER`](#rectangles) |
| `uint32_t __builtin_fillr(void *desc)` | v6 | [`FILLR`](#rectangles) |
| `uint32_t __builtin_movek(void *desc)` | v6 | [`MOVEK`](#rectangles) |
| `uint32_t __builtin_mmio_read32(const volatile uint32_t *reg, uint32_t *out)` | `--isa=5.1` | [one checked read](#blocks-and-checked-mmio) |
| `uint32_t __builtin_mmio_write32(volatile uint32_t *reg, uint32_t value)` | `--isa=5.1` | [one checked write](#blocks-and-checked-mmio) |

A wrong argument count is an error, "'__builtin_ei' takes 0 arguments".

## Target options

- `--isa=3` writes a [C32N v3 image](../isa/native-v3.md#native-image), whose header is `43 33 32 4e 03 00 00 00`, and its `-S` assembly starts with `.version 3`. ISA v3 and later may use `SETTVEC`: `__builtin_settvec`, or `SETTVEC` in a HolyC32 `asm` block, is otherwise an error, "'__builtin_settvec' needs native ISA v3; compile with --isa=3". The default is `--isa=2`, the C32N v2 image.
- `--isa=4` writes a [C32N v4 image](../isa/native-v4.md#native-image), whose header is `43 33 32 4e 04 00 00 00`, and its `-S` assembly starts with `.version 4`. The language is that of `--isa=3`. Only the layout differs, and start.c sets the heap end from it ([startup](../abi/c-calling-v1.md#startup)).
- `--isa=5` writes a [C32N v5 image](../isa/native-v5.md#images-and-tools), or v5 code in an ELF
  object. Assembly output starts with `.version 5`. Pair operations and the extended context
  builtin are available on this target.
- `--isa=5.1` selects the extension to native ISA v5 and writes `.version 5.1` assembly.
- ELF objects can target v2, v4, v5 or the v5.1 profile and carry the usual [ELF format](../abi/elf-v1.md).
  `--isa=3` requires standalone output with `--compile-all`. Invalid versions produce
  a diagnostic listing 2, 3, 4, 5 and 5.1.
- `__CONS32_ISA__` reports the major ISA, 2 through 5. `__CONS32_PROFILE__` is 1 for v5.1
  and 0 for every earlier target. Both are available in the runtime and program sources.
- `-nostart` leaves `compiler/runtime/start.c` out of the program and links the rest of the runtime as usual. The program must define `_start` with start.c's contract ([startup](../abi/c-calling-v1.md#startup)): the code at address 0 calls it and halts with its result, and it clears BSS and sets up the heap and console itself if it uses them. A program without one is an error, "-nostart needs a definition of _start". Since start.c also defines `abort`, `exit` and `abs`, a `-nostart` program may define them, and must if it calls them.

## Blocks and checked MMIO

The five block builtins evaluate their three operands once in source order. The count is in words
for `MOVEW`, `FILLW` and `OUTW`, and bytes for `MOVEB` and `FILLB`. A count above `0x7FFFFFFF`
returns unchanged without accessing either address. In-range counts use the native operation,
including zero, overlap detection, and the alignment and memory rules. The return is the remaining
count, zero on completion. A flagged refusal preserves the completed prefix or suffix. The higher
bit that forces reverse traversal is available through raw assembly. [Native v5.1 blocks](../isa/native-v5.1.md#chunks-and-progress)

The MMIO builtins evaluate both arguments before saving and clearing IE. They execute the one
explicit full-word device operation, immediately capture `RDCTX 18`, and restore the saved IE on
completion. The result is zero on acceptance or the exact refusal kind including the write bit.
The read additionally stores the sampled word, including `0xFFFFFFFF` on a flagged refusal, in the
caller's aligned writable RAM output. The output store follows the capture. Ordinary memory
transactions and interrupts can change the CPU's transient reply afterward. The result remains
exact at a saturated sticky count. Strict refusal and ordinary bus errors take their architectural
trap paths. [Device refusal context](../isa/native-v5.1.md#device-refusal-context)

## Rectangles

The three rectangle builtins push their one operand, the address of an 8-word rectangle
descriptor, and execute `MOVER`, `FILLR` or `MOVEK` ([native v6 rectangle
operations](../isa/native-v6.md#rectangle-operations), [ADR 0029](../../docs/adr/0029-fast-block-operations.md)).
The result is 0 when the rectangle is done, or the units outstanding after a flagged refusal.
The descriptor's validation traps with reason 15, exactly as the instruction does.

Programs do not name these builtins. They include the arch header `system/include/cons32_block.h`,
installed as `/SYS/INCLUDE/cons32_block.h` for the guest `CC`, which defines `Cons32Rect`, whose
eight `uint32_t` fields `dst`, `src`, `dst_stride`, `src_stride`, `width`, `rows`, `done` and `key`
are the descriptor words in order, and four static inline functions that work in C and HolyC32:

| Function | Effect |
| --- | --- |
| `void cons32_rect_set(Cons32Rect *r, void *dst, const void *src, uint32_t dst_stride, uint32_t src_stride, uint32_t width, uint32_t rows)` | Sets words 0–5 and zeroes word 6 (`done`); leaves `key` |
| `int32_t cons32_copy_rect(Cons32Rect *r)` | `MOVER` |
| `int32_t cons32_fill_rect(Cons32Rect *r)` | `FILLR`, storing bits 7:0 of `src` |
| `int32_t cons32_copy_rect_key(Cons32Rect *r)` | `MOVEK`, skipping source bytes equal to bits 7:0 of `key` |

A HolyC32 `asm` block may also write the mnemonics directly, after pushing the descriptor's
address, for example `LIT &desc; MOVER; DROP`.

## Interrupt handlers

```c
__interrupt void timer_tick(void);   /* lets __builtin_setivec install it before its definition */

__interrupt void timer_tick(void)
{
    *CONS32_IRQ_ACK = 1;
    ticks++;
}

__builtin_setivec(timer_tick);
```

`__interrupt` is a function specifier, written among the declaration specifiers in any position, like `inline`. It means exactly what HolyC32's `interrupt` prefix means ([HolyC32 interrupt handlers](holyc32-v1.md#interrupt-handlers)), and the code is the same: `ENTER m`, the body, `LEAVE`, `IRET` ([C calling convention](../abi/c-calling-v1.md#interrupt-handlers)). HolyC32 accepts `__interrupt` as well.

- It applies only to a function declared at file scope, which takes no parameters and returns `void`. The errors are those of HolyC32, with the C wording: "'__interrupt' applies only to functions", "interrupt handler 'X' must be defined (declared) at file scope", "... cannot take parameters", "... must return void". `__interrupt` in a parameter, a member or a type name is the first of these.
- Every declaration of a handler that says `__interrupt` (or HolyC32's `interrupt`) and every definition must agree, so a C prototype with `__interrupt` followed by a definition without it is "conflicting declarations of 'X': declared earlier as an interrupt handler". A C prototype without `__interrupt` is not compared, as before.
- A handler cannot be called directly, in either dialect: "cannot call interrupt handler 'X' directly; install it with SetInterruptHandler or __builtin_setivec".

## Source tags

```c
__shared uint32_t ticks;             /* an interrupt handler writes it */
Task *__shared running;              /* the pointer itself is written by a task switch */
#define TIMER ((__device uint32_t *)0xF0052000)  /* a device register */
```

`__shared` and `__device` are type qualifiers, written wherever `volatile` may be
([ADR 0035](../../docs/adr/0035-value-model.md#2-source-tags)). Both are accepted in HolyC32 as
in C ([HolyC32 source tags](holyc32-v1.md#source-tags)). The compiler keeps and reuses the values
it reads from untagged objects ([value reuse](../abi/c-calling-v1.md#value-reuse)), so data that
changes behind the code's back must say so:

- `__shared` marks data an interrupt handler or another task writes. Every read is fresh and
  none is kept. It compiles exactly as `volatile`, which stays accepted and means the same.
- `__device` marks a hardware register. Every read is fresh, and its accesses are never merged,
  dropped or reordered relative to each other.

They are kinds of volatile, and every rule for `volatile` applies to each:

- They combine with each other and with `volatile` and `const`; an object with `__device` among
  its qualifiers is a device object.
- Before the `*` a tag qualifies the pointed-to object, after it the pointer: `__shared int *p`
  reads `*p` fresh, `int *__shared p` reads `p` fresh.
- A member of a tagged record is tagged, and a tagged array's elements are.
- A pointer to tagged data converts to a pointer to any kind of volatile, but not to an untagged
  one: "assignment discards '__shared' qualifier" names the kind dropped, `__device` before
  `__shared` before `volatile`.
- Two declarations of one object are compatible when both or neither are volatile of some kind;
  the object then has every kind either says. An untagged and a tagged declaration conflict,
  "conflicting types for 'X'".
- `sizeof`, alignment and layout are unchanged.

`cons32.h` defines both as `volatile` when `__CONS32__` is not defined, so headers that use them
still compile on the host. Its registers are `__device` pointers, and its device memory windows,
which the devices write as well, `volatile` ones.

## Interrupt control

`__builtin_ei()` and `__builtin_di()` set and clear IE ([native ISA v2](../isa/native-v2.md#interrupts)). `__builtin_setivec(X)` installs handler X, which must be an interrupt handler's name or `&X`, as for `SetInterruptHandler`; anything else is "'__builtin_setivec' needs an interrupt handler".

## Trap handler

`__builtin_settvec(frame, handler)` pushes frame, then handler, then executes `SETTVEC` ([native ISA v3](../isa/native-v3.md#opcodes)). frame is the 76-byte trap frame, whose words 13–18 (offsets 52–72) the program writes with the trap stack, and whose STATUS it sets to 0, before the call ([kernel protocol](../isa/native-v3.md#kernel-protocol)). handler is any function of type `void (void)`. A handler of 0 removes the handler.
On v5.1 the frame reserves [one additional word](../isa/native-v5.1.md#trap-delivery)
at offset 76 for the refusal cause.

The handler is entered by trap delivery, not by a call, on the trap stack with FP at its return-stack base, an empty return stack and IE clear. An ordinary C function works: its `ENTER` builds its frame on the trap stack. It must never return, because no return address exists. It reads the frame, and typically kills the task, frees the frame by writing 0 to STATUS and switches to another task with `__builtin_switch_context(0, next)`, or halts.

## Context registers

`__builtin_rdctx(code)` pushes the selected context register with `RDCTX code`
and returns it as a `uint32_t`. The code is an integer constant expression and
becomes the instruction's operand word. Selectors 0–7 are DSP, RSP, DS_LIMIT,
DS_BASE, RS_LIMIT, RS_BASE, FP and IE. Native v5 adds the pair base, cursor and
limit at 8–10. With `--isa=5.1`, selectors 11–14 read the sticky fault fields
and control, 15–17 read the [clock context](../isa/native-v5.1.md#clock-context)
and 18 reads the latest explicit bus refusal. The compiler diagnoses codes
outside the selected profile's range. In v5.1, `__builtin_wrctx(code, value)` requires a
constant writable selector (0–7, 11–14 or 17). Only the value expression is evaluated at
runtime. Stack and interrupt registers retain the native `WRCTX` semantics.

## Context switch

```c
void __builtin_switch_context(uint32_t *save, uint32_t *load);
```

It saves the running context into the block at save, unless save is 0, and continues the context in the block at load. A context block is eight words:

| Word | Offset | Register | `RDCTX`/`WRCTX` code |
| --- | --- | --- | --- |
| 0 | 0 | DSP | 0 |
| 1 | 4 | RSP | 1 |
| 2 | 8 | FP | 6 |
| 3 | 12 | DS_LIMIT | 2 |
| 4 | 16 | DS_BASE | 3 |
| 5 | 20 | RS_LIMIT | 4 |
| 6 | 24 | RS_BASE | 5 |
| 7 | 28 | IE | 7 |

**Resuming.** A context saved by the call continues after that call, with its stacks, frame and IE as they were at the call. A value the caller had on its data stack, such as the left operand of `x + (__builtin_switch_context(a, b), 0)`, is still there.

**Fresh contexts.** A kernel builds a context that starts at a function `entry` this way: a return stack holding the one word `entry`, so RSP addresses it and RS_BASE is RSP + 4; FP = RS_BASE; an empty data stack, DSP = DS_BASE; and IE. The context starts at `entry`'s first instruction with that IE. `entry` must never return, since its return stack holds no return address.

**Code.** Each call compiles to the sequence below, where `P` is a two-word static the compiler allocates for the call (shown as an anonymous `__D` symbol in `-S` output) and `save` and `load` stand for the code of the arguments, evaluated left to right. Every instruction is exempt from the peephole pass. The labels are internal.

```text
        save                    ; the arguments, left to right
        load
        CALL Ls                 ; pushes the address of JMP La, where a saved context resumes
        JMP La
Ls:     LIT P+4; STORE          ; stash load
        LIT P; STORE            ; stash save: the data stack is now as it was at the call
        LIT P; LOAD; JZ Ld      ; save = 0: discard the running context
        SPILL
        RDCTX 0; LIT P; LOAD; STORE                 ; DSP, before RDCTX pushed
        RDCTX 1; LIT P; LOAD; LIT 4; ADD; STORE     ; RSP, with the address CALL pushed
        RDCTX 6; LIT P; LOAD; LIT 8; ADD; STORE     ; FP
        RDCTX 2; LIT P; LOAD; LIT 12; ADD; STORE    ; DS_LIMIT
        RDCTX 3; LIT P; LOAD; LIT 16; ADD; STORE    ; DS_BASE
        RDCTX 4; LIT P; LOAD; LIT 20; ADD; STORE    ; RS_LIMIT
        RDCTX 5; LIT P; LOAD; LIT 24; ADD; STORE    ; RS_BASE
        RDCTX 7; LIT P; LOAD; LIT 28; ADD; STORE    ; IE
Ld:     DI
        LIT P+4; LOAD                               ; the floor: load stays on the stack
        DUP; LIT 20; ADD; LOAD; WRCTX 4             ; RS_LIMIT
        DUP; LIT 24; ADD; LOAD; WRCTX 5             ; RS_BASE
        DUP; LIT 4; ADD; LOAD; WRCTX 1              ; RSP
        DUP; LIT 8; ADD; LOAD; WRCTX 6              ; FP
        DUP; LIT 12; ADD; LOAD; WRCTX 2             ; DS_LIMIT
        DUP; LIT 16; ADD; LOAD; WRCTX 3             ; DS_BASE
        LIT P+4; LOAD; LIT 28; ADD; LOAD; JZ Lr     ; the new context's IE
        LIT P+4; LOAD; LOAD; WRCTX 0                ; DSP, last
        IRET
Lr:     LIT P+4; LOAD; LOAD; WRCTX 0                ; DSP, last
        RET
La:
```

The writes follow the task-switch order of [native ISA v2](../isa/native-v2.md#context-registers): RS_LIMIT, RS_BASE, RSP, FP, DS_LIMIT, DS_BASE and DSP last, and nothing between the return-stack writes and the final `IRET` or `RET` uses the return stack. That instruction pops the new context's resume address: `JMP La` for a context this sequence saved, `entry` for a fresh one. `IRET` sets IE to 1. `RET` leaves it as `DI` left it, 0. So the new context continues with its own IE whatever IE the switch ran with.

**Data stacks.** The sequence runs on the old context's data stack until it writes DSP. Let D be DSP at the call, after the arguments were stashed. The floor entry at D − 4 stays below the working entries from the `LIT P+4` after `Ld` to the DSP write. The `WRCTX 3` drops it from the chip and leaves DSP at D − 4, and it is never read again. So while the new DS_LIMIT is in force, the sequence pushes only while DSP is D − 4 or D − 8 and pops only while DSP is D − 8 or D − 12, never at D. The requirements are:

- The new context's DS_LIMIT must differ from D − 4 and D − 8, and its DS_BASE from D − 8 and D − 12. Two data stacks that do not overlap meet this whenever the old one has room for four more entries. In particular adjacent stacks, one's DS_BASE being the other's DS_LIMIT, are allowed in both directions, although the old context's D is its DS_BASE when it switches with an empty stack.
- `SPILL` makes the old stack's RAM image complete before the save. When save is 0 the old stack is not spilled, and its entries are lost.

**Interrupts.** Interrupts are disabled from `Ld` on, so the load is never interrupted. The save runs with the IE of the call, and an interrupt taken there runs on the old context's stacks and returns before the save goes on, which is harmless. `P` is shared by every execution of one call site, so an interrupt handler that itself switches contexts must not interrupt a switch: a kernel calls it with interrupts disabled. The saved IE is the IE at the call.

## Context switch v5

`__builtin_pairset(tuple)` passes three aligned words containing the base, cursor and exclusive
limit to [`PAIRSET`](../isa/native-v5.md#pair-tuple), including its descriptor and bounds checks.
`__builtin_switch_context_v5(save, load)` keeps the original block's eight leading words and
appends these three words at offsets 32, 36 and 40. It reads them with `RDCTX 8` through
`RDCTX 10` when saving. After `DI` and with the outgoing stack registers still installed,
it duplicates the incoming load pointer, adds 32, and executes `PAIRSET`. It then restores the
original prefix in the established order, with DSP last. Fresh v5 contexts supply a valid tuple.
The eight-word `__builtin_switch_context` uses its original sequence on all targets.

## Context switch v5.1

The sixteen-word `__builtin_switch_context_v5_1` preserves the v5 prefix and adds the count,
first address, kind, strict control and saved high clock word at offsets 44, 48, 52, 56 and 60.
It samples old IE before `DI` and finishes saving and loading with interrupts disabled. The
return resumes with the saved IE, using the established DSP-last sequence. The load writes
selectors 11, 12, 13, 14 and 17 in that order. This restores FIRST and KIND even when COUNT
is zero, since writing zero to COUNT clears both. Clock sampling registers 15 and 16 and
the transient transaction reply are outside the context block.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
