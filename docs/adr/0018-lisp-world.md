<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0018 · Phase 5e Lisp world

**Status:** Proposed.

## Context

CONS-32's application language is a Common Lisp subset. A person or an agent should be able
to edit a definition in a live session and see it used on the next call. Errors such as a bad
argument belong in a debugger with conditions and restarts. The Lisp world follows the CADR
model and runs on CONS-32. [ADR 0010](0010-phase5a-platform-and-compiler.md) · [CADR research](../research/cadr.md)

The OS rework delivered the page-pool and stack layout of ADR 0016. The system utilities
decision, ADR 0015, continues to cover self-hosting, boot sessions and the FAT disk. Phase 5e
targets the delivered interfaces, including M2's per-program libc and page ownership.
[System utilities ADR 0015](0015-system-utilities.md) · [Memory layout ADR 0016](0016-memory-layout.md)

## Decision

- **Bootstrap on CONS-32.** `cons32cc` builds a small C core including an interpreter. The core
  interprets the Lisp compiler's seed sources once. The compiler emits native code for itself,
  then independently rebuilds itself and compares canonical output bytes. The interactive world
  uses compiled Lisp. The C core is an explicit exception to the languages-by-layer decision in
  [ADR 0011](0011-phase5c-kernel.md).
- **Reuse CPU v1.** Add only a pair-tuple setter and read-only context selectors in microcode.
  Preserve existing tagged fixnums and conses. Use a header-object tag and an immediate tag for
  the rest. The proposed native ISA and C32N version is v5 because the delivered ADR 0016 layout
  uses v4. [Native ISA v4](../../spec/isa/native-v4.md)
- **Keep one world per kernel task.** Logical Lisp processes and frames are heap-managed and
  yield at safe points. The collector is precise, incremental and nonmoving, with a documented
  slice target and vblank-budget verification. Small native code blocks reuse program-owned pages.
  The kernel keeps pair bindings and trap guards per task. A symbol's function cell supplies
  the current definition at each named call.
- **Use conditions before hardware faults.** Type, arithmetic, allocation and stack checks signal
  Lisp conditions. A one-shot kernel guard can route a precisely matched native trap to a fresh
  entry on the same task's stack slots. Lisp unwinds the retained logical frames. This extends
  the kernel trap policy of ADR 0011 and retains fatal handling for other machine faults.
- **Save a relocatable logical band.** Save quiescent world objects, definitions and native code
  to the guest disk. Boot the band without recompilation. The text REPL, debugger and MCP may all
  drive the same world. GUI, game APIs, asset editing and HolyC32 interoperability come later.

## Consequences

The runtime owns Lisp memory, compilation and recovery. Kernel shims remain available for
native services. A live function frame keeps its original definition until it returns. Image
restore reconstructs identities and addresses, then calls the session entry with fresh process
state. Old native image versions retain their own microcode. Collector latency and compiler fit
on the 16 MiB reference board are implementation acceptance criteria.

[Technical design](../superpowers/specs/2026-11-27-lisp-world-design.md) · [Implementation plan](../superpowers/plans/2026-11-27-lisp-world.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
