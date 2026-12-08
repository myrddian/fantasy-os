<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CPU ABI and ISA dependencies outside the code generators — audit, 2026-11-28

The owner said the CPU calling convention will change in a few PRs, and that the compilers, Lisp's included, will optimise more aggressively. This audit lists the code outside the code generators that depends on ABI or ISA details. It is read-only and fixes nothing.

Scope: `kernel/`, `boot/`, `compiler/runtime/`, `system/`, `tools/ld` and `tools/make`. The tests under `kernel/test/` and `tests/` also hard-code opcodes and frame offsets, and need the same treatment.

## A. Avoidable dependencies

These break silently. Fix them first.

1. **`system/lisp/guest_trap.c:25-40`** compares a compiled function's code against a 12-word opcode image to find its `DIV`.
   - Any change to codegen breaks Lisp's divide guard.
   - Fix: a compiler-supported way to guard a function, or check the divisor in plain C.
2. **`system/lisp/device/invoke.HC`** is hand-written assembly that assumes:
   - parameters homed at FP-4, -8 and -12;
   - arguments pushed onto the data stack;
   - a TOS return;
   - a `LEAVE; RET` epilogue.

   Fix: a plain-C call through a function pointer, or a documented compiler builtin.
3. **`system/lisp/module_code.c`** hard-codes ISA v5 opcode numbers and an 8-word block prologue to validate compiled Lisp.
   - Fix: take the opcode and frame constants from one generated header shared with the Lisp compiler, and bump `MODULE_ISA` on every encoding change.
4. **`system/lisp/module_bridge.c` and `native_entry.c`.** Lisp native code calls C bridge functions directly.
   - Fix: document the bridge as a stable ABI, with a signature test or a trampoline.
5. **`kernel/trap_guard.c:104-163`** pattern-matches the instruction words around a device access, `LIT; LOAD/STORE; [LEAVE;] RET`.
   - Fix: use `__builtin_mmio_*` and drop the disassembly.
6. **Data-stack home range checks** in `compiler/runtime/profile/memory.c`, `system/libgfx/transfer.c`, `system/libsnd/sram.c` and `system/lisp/sequence_range.c`. They assume where the compiler puts locals.
   - Fix: one arch-owned predicate, `cons32_block_op_ok(ptr, len)`.
7. **`kernel/owner.c:31-33` (`calling_program`)** reads the return address at FP+4 to choose the owning program for:
   - `PagesTake` and `PagesGive`;
   - pairs;
   - trap guards.

   Inlining or a frameless leaf misattributes page runs, which is security-relevant.
   - Fix: an arch-layer `KernelCaller()` or `__builtin_caller_pc()` that the compiler never inlines.
8. **`kernel/trap.c:65-82`** walks the frame chain for backtraces.
   - Fix: an arch-layer `arch_walk_frames()`, with the frame chain kept as an ABI guarantee.
9. **Generator-supplied symbols:** `__cc_halt`, `__cc_toplevel`, `__cc_main` and `__cc_entry`, used in `kernel/panic.c`, `compiler/runtime/start.c` and `tools/ld/ld.h`.
   - Fix: list them once in the ABI spec, and have the linker and loader check them.
10. **`kernel/boot.c:60-72`** assumes the word `FFFFFFFF` traps.
    - Fix: a named `ARCH_TRAP_WORD` constant, with a test.
11. **Shims** (`kernel/symbols.c`, `kernel.h`, `owner.c`) are written as `JMP` plus a target, 8 bytes each.
    - Fix: `arch_write_shim()` and `ARCH_SHIM_SIZE`.
12. **`kernel/sched.c` `enter()` and `Schedule()`** rely on call-site ordering for trap recovery.
    - Fix: mark them not inlinable, or restructure them.
13. **Machine builtins treated as barriers.** `__builtin_rdctx`, `wrctx`, `di`, `ei` and `mmio_*` must be volatile barriers to the optimiser. They appear in `kernel/timing`, `system/libgfx` and `system/libsnd`.
    - Fix: state it in the spec, and add `arch_irq_save()` and `arch_irq_restore()`.
14. **Varargs through shims.** No source change is needed, but add a test that calls `Print` with 0..N variadic arguments through its shim.

## B. Machine-dependent code not yet in one arch layer

- **Task context:** layout and fresh context in `kernel/kernel.h` and `kernel/slots.c`, and the switch builtins.
- **Trap delivery** in `kernel/trap.c`: frame indexes, `settvec` and the trap stacks.
- **Interrupt entry** in `kernel/sched.c`, plus the profile-only `rdctx` splits.
- **The pair arena registers** in `kernel/pairs.c` and `trap_guard.c`.
- **Fixed stack sizes:** 16 KiB slots, the trap stacks and Lisp's `STACK_RESERVE`. More aggressive inlining can overflow them.
- **The heap end** in `compiler/runtime/start.c`, set by `rdctx(2)` and `__CONS32_ISA__`.
- **Relocations.** Only `R_CONS32_32` exists, in `kernel/elf.c`, `kernel/reloc.c` and `tools/ld`. PC-relative or compressed code needs new relocation types in all of them.
- **Persisted Lisp bands** tag native code with `MODULE_ISA=5`. Bump it with every encoding change.

Suggested fix: a `kernel/arch/` layer that owns the task context, trap entry, shims, the trap word, caller lookup and stack sizes.

## C. Already isolated

- **`tools/make`.**
- **`tools/ld`,** apart from relocations.
- **Lisp logical frames:** heap objects, with no native frame walking.
- **`system/shell` and `system/tools`.**
- **Most of `libgfx` and `libsnd`.**
- **Struct layouts** follow C rules only.

## Suggested order

1. Fix A1, A2, A5, A6 and A7, which fail silently.
2. Build `kernel/arch/` for group B.
3. Make one coordinated bump of `MODULE_ISA`, the band version and the ABI spec when the new convention lands.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
