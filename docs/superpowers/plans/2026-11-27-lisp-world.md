<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 5e Lisp world implementation plan

- [Technical design](../specs/2026-11-27-lisp-world-design.md)
- [ADR 0018](../../adr/0018-lisp-world.md)
- [Delivery graph and approval ledger](2026-11-27-lisp-world-delivery.md)
- [Verification and measurements](2026-11-27-lisp-world-verification.md)
- [Lisp v1](../../../spec/lang/lisp-v1.md), [native v5](../../../spec/isa/native-v5.md),
  [kernel v3](../../../spec/abi/kernel-v3.md) and [band v1](../../../spec/lisp/band-v1.md)

Each stage ends with a runnable artifact and an observable check. The first slice was verified
on the OS rework at `0dd2e77`. The integration baseline includes M2, the delivered page pool,
FAT v2 and native v4 boot. The numbered specifications remain proposals.

## Stage 0 · Recheck the OS integration boundary

- [x] Recheck merged main, the system utilities and layout branches, and the OS rework. Retain
  ADR 0015 for system utilities, ADR 0016 for the layout, and ADR 0018 for this world. Record the
  delivered page APIs, run accounting, native version, boot session and FAT interfaces.
- [x] Confirm the layout-only v4 and keep existing image selection stable. Confirm the proposed
  v5 extension and the C32N header against the OS rework. Record which `RAM_SIZE` and kernel
  requirements are exercised by the 16 MiB reference configuration.
- [x] Assemble the shipped native microprogram and record occupied microwords and dispatches.
  Capture a boot, shell, device and debugger baseline on the actual integration branch.

**Exit check** A baseline kernel boots using the delivered stack and page layout, starts a
program by symbol and exercises a page run and the existing fatal trap path.

M2 landed on GitHub `main` at `1b707d3` after the first slice. The bootstrap uses M2's
per-program libc link, and the proposed page services follow its calling-program ownership
rules. The delivery ledger records the verification of the port. [M2 PR](https://github.com/myrddian/fantasy-os/pull/15)

## Stage 1 · Tagged C core and interpreter

The first slice runs as `/BIN/LISP` from the system disk. It accepts one ASCII form per line,
reads atoms and dotted pairs, and evaluates basic lexical functions and checked fixnum operations.
Its two fixed page runs belong to the loaded Lisp program. It uses C depth limits while the
incremental collector and logical frames are pending. `make test-lisp` exercises the guest path through MCP.

- [x] Build `/BIN/LISP` with `cons32cc`, using only guest kernel calls for console and files.
  Split tags and arena access, allocation, symbol interning, reading, printing, evaluation,
  builtins and console editing by responsibility. Author an original Lisp compiler seed.
- [x] Implement typed object access, the pair arena interface or a private fixture adapter,
  tagged arguments, basic lexical closures, reader/printer and the seed language subset.
  Use explicit temporary roots and validate allocation sizes before committing metadata.
- [x] Bring up the guest REPL on the text console. Add guest fixtures for exact tag words,
  malformed reader inputs, lexical scopes, argument binding and full image allocation failure.

**Exit check** Boot the guest kernel, run `/BIN/LISP`, type a closure and dotted pair through
MCP, and read the expected values back. This stage runs the interpreter.

## Stage 2 · Safe points, processes and collection

- [x] Put call, dynamic binding and unwind state in typed logical frames. Add ready and waiting
  queues, per-process roots and bounded dispatcher steps. Verify existing task isolation.
- [x] Implement incremental precise mark and sweep, worklist metadata, insertion barriers,
  native and C roots, emergency reserve, and metadata slicing. Exercise pointer writes during
  root scan, after an object is scanned, during sweep, and across task preemption.
- [x] Test long logical recursion and bounded native-stack headroom. Run allocation pressure
  alongside a synthetic 60 Hz deadline client and a separate kernel task. Record collection
  pauses, allocation waiting and missed deadlines separately. Tune or split work to meet
  the 16,000-edge slice target on the worst measured path.

**Exit check** Retain a closure and a mutable cycle across collection, recycle their cells
after dropping roots, and finish a deeply nested Lisp call using the original native slots.

## Stage 3 · Native ISA and kernel services

- [x] Add `PAIRSET`, read-only pair context access, v5 delivery reason 13, new boot microcode
  selection and the eleven-word compiler context switch for the v5 kernel. Preserve v1–v4
  output, timing contracts and image loading. Confirm assembled store budgets and ROM/disk
  selection with the delivered OS tools.
- [x] Add low-end program-owned code page runs and per-task pair binding. Test invalid and wrapping
  descriptors, range boundaries, task switching, kill and trap cleanup, and page reuse.
- [x] Implement the kernel one-shot guard and copied recovery record. Test mismatched PCs or
  reasons, busy guards, slot reuse, a matched native divide, faults while holding kernel locks,
  and fallback to existing debugger and crash behavior.

**Exit check** A literal native v5 fixture isolates pair tuples between tasks and a guarded
hardware trap re-enters its own task. Representative older images and the ordinary crash
probe still pass. This stage lands only after Stage 0.

## Stage 4 · Self-compiled native Lisp

- [x] Implement Lisp passes for macro expansion, scope and captures, continuations, checked
  arithmetic, native emission, relocations and code-module writing. Freeze the runtime helper
  ordinals with a small ABI fixture. Test native entry/return against the C convention.
- [x] Emit B1 with the interpreted compiler and B2 with B1 on the guest. Compare their canonical
  bytes at two page placements and run a program with the rebuilt compiler. Require native
  definitions throughout the normal REPL after bootstrap.
- [x] Fill out the Tier 1 forms, multiple values, type operations, macros, structs and exact
  struct method dispatch. Test an active old definition and a fresh named call after the
  function-cell store while a background process continues.

**Exit check** The guest compiler rebuilds itself and reports byte equality. A worker evaluates
the new function on the next call while a previously captured function still works.

## Stage 5 · Conditions and the REPL debugger

- [x] Implement handler scopes, restart selection and logical unwinding through cleanup records.
  Present bounded logical frame summaries over the console and use safe replacement arguments
  or the top-level abort restart. Cover special bindings and multiple values across each transfer.
- [x] Integrate kernel trap reentry with a published Lisp safe point. Independently exercise an
  actual native divide trap and confirm the Lisp task, logical trace and cleanup survive.
- [x] Fill out the fixed-point and console behavior. Test exact arithmetic boundaries and table
  values, ordinary `(CAR 5)` and division by zero, a handler return, `USE-VALUE`, `ABORT`, and
  continued evaluation. Exercise fatal debugger state separately with an unarmed fault.

**Exit check** From MCP, enter both language errors, choose restarts and evaluate another form
in the same world. A distinct low-level fixture proves actual guard delivery and recovery.

## Stage 6 · Band save, warm boot and delivery

- [x] Implement canonical object and code records, slot generation and checks, staged load and
  rollback, and a guest session config or shell launch for the Lisp world. Exercise bad sizes,
  versions, checksums, references and relocations, interrupted output and disk space pressure.
- [x] Save a definition, closure and shared cyclic graph, then boot that disk in a new machine
  with a different page placement. Verify no compiler pass runs on warm boot. Test `EQ`
  within the reloaded graph, a retained definition and a new redefinition.
- [x] Run the MCP end-to-end REPL and native-tool checks and a true disk-out/boot cycle. Verify
  the cold C32N boot path and on-disk session configuration. Publish commands, reproducible
  transcript, microcode counts, the 16 MiB memory footprint, and measured collection results.
- [x] Run `make test` from the repository root. Add the fast semantic, load and guard fixtures
  to the regular suite. Exercise the bounded desktop disk cycle in `make test-all`. Keep the
  full compiler rebuild and its production-disk desktop cycle as explicit integration targets
  for runs that require those checks.

**Exit check** The desktop and MCP run a guest-native Lisp REPL from a saved world. Compiler
rebuild, live redefinition, both checked errors and a real guard recovery are repeatable.

The bounded delivery passed on Darwin. The recorded compiler rebuild uses the LE09
revision. The final compiler rebuild and the desktop roundtrip using that production disk
remain on-demand checks. [Verification and measurements](2026-11-27-lisp-world-verification.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
