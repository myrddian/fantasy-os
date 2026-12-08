<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# ADR 0036 — SSA optimisation and data-stack allocation

**Status** Accepted. [ADR 0037](0037-default-ssa.md) supersedes the original opt-in decision.

## Decision

SSA initially shipped as an opt-in backend. Both `--ssa` for an individual translation and
`CONS32CC_SSA=1` for a whole system explicitly select it.
`--no-ssa` selects the tree walker, stack-resident locals and straight-line value reuse.
The flags work for relocatable ELF and native images. Both paths use the same calling convention.

Use the SSA path when comparing generated code or when its measured workload trade-offs are
appropriate. It improves the four fixed-end workloads together and reduces memory traffic over
the complete console script. Near-expiry lateness is 9/10 clocks on SSA and 12/13 on normal.
After integrating main at `5998179`, the first 60M console edges spill 187 words on SSA and
185 on normal. The complete script spills 29,763 and 40,021 respectively.
The normal and SSA images both exceed the 8,295-clock masked-span limit during loading.
The whole-system SSA debug-frame REPL reached 9,766 clocks in a locked heap free followed by
a pending timer interrupt. Bounding the buddy allocator’s root-size calculation reduced that
interval to 7,516 clocks. Forcing the same overlap on normal with debug frames took 7,517.
See the [allocator verification](../research/ssa-optimisation-tactics.md#verified-allocator-follow-up).
The loader remains separate work. The post-tick FIFO admission cutoff is now 4,000 clocks.
With the earlier 5,000-clock cutoff, the whole-kernel SSA debug-frame build admitted an F12
switch late in a masked interval and took 8,588 clocks. The revised cutoff brought that phase to 7,175 clocks. It took 6,172
clocks before the main integration and now takes 6,273. The pre-tick cutoff remains 2,500 clocks. See the
[kernel interrupt-window rules](../../spec/abi/kernel-v6.md#interrupt-windows).

## Transformation and placement

1. Lift each eligible function's frame code into basic blocks, block parameters and SSA values.
   A memory value orders effects. SCCP resolves branches, GVN reuses dominating values and
   forwards tracked stores, LICM hoists eligible loop invariants, and DCE removes dead work.
2. Use dominance, liveness and parallel edge copies to reconcile values at joins. Use loop
   depth to weight blocks by 1, 8, 64, 512 or 4,096. The allocator can hold a value on the data
   stack, leave it as a temporary, remake it, or put it in a RAM frame. The machine has 64
   on-chip data-stack words. The measured expected caller depth is 31 words, the per-function
   soft cap is 12 slots, and the deepest near stack operand is 62. Calls also reserve headroom.
3. Open slots for the regions that need them, coalesce compatible lifetimes, and close dead
   suffixes before calls in single-entry, forward regions whose leaves all return. A dead word under a context switch costs
   RAM traffic even when the data stack fits on chip. On an acyclic path, four guaranteed
   protected accesses in an address's defining block can justify holding that address. Each
   load and store still executes.
4. Schedule pure expression trees, lower parallel copies and remove redundant adjacent
   shuffles in generated code. An immediate ADD can update the top slot in place. Reverse signed comparisons where that removes an exchange.
   Preserve pinned instructions, table words and labels. Layout can reorder independent
   literals and pad a hot loop head for instruction fetch.
5. For repeated calls with frame traffic and multiply guarded nested retries, compare two
   complete emissions. Choose normal when its loop has no frame traffic and its weighted clock
   estimate beats SSA outside the 1.5% band. This recovered the graphics `save_copy` loop.
   Applying a clock-only guard to all functions raised REPL spills. `--no-ssa-guard`
   disables this choice for measurement.

A failed lift, unrepresentable control flow or failed emission check falls back to the original
body. Diagnostic reports distinguish refusal, lowering failure and selection of normal code by
the guard. `--ssa-dump`, `--ssa-report` and `--ssa-naive` support inspection and differential
testing. Interrupt entries, variadic functions and native-context operations are among the
reasons to keep the existing path. `--frames` preserves an FP frame in every emitted function.

## Memory and calls

The compiler tracks untagged storage across control flow when its memory proof permits it.
Volatile, shared and device accesses retain their number, order and freshness. The phase 2
sweeps of kernel data and polling loops required no additional object tags. The audited
objects and exceptions are recorded in [ADR 0035](0035-value-model.md).

Direct-call inlining is independent of SSA. `--auto-inline` uses body size, single-site use and
loop weight under a growth budget. A source hint influences ranking, `__noinline` vetoes a
copy and an impossible `__always_inline` direct call is diagnosed. The compiler retains a
callable out-of-line definition. Unresolved call chains, possible recursion, interrupt and
variadic callees, and machine-context observers constrain eligibility. Automatic inlining stays
opt-in because it raised REPL spills in the independent trial. See the
[inliner design](../superpowers/specs/2026-12-01-compiler-inlining.md) and
[calling convention](../../spec/abi/c-calling-v1.md).

## Evidence and follow-up

See the [phase 2 close-out measurements](../research/ssa-phase2-closeout.md) for the workload
boundaries, dynamic and static comparisons, stack traffic, interrupt attribution and historical
baseline. The [integrated follow-up](../research/ssa-optimisation-tactics.md#integrated-results) records
the final compiler comparison, physical stack transfers, timer calibration and the owner’s ADD decision.
Type-based alias analysis, a profitability test for LICM, broader multi-use temporary
placement and profile-guided weights through `ssa_block_weight` remain future work.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
