<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Phase 5e delivery graph and approval ledger

[Implementation plan](2026-11-27-lisp-world.md) · [Technical design](../specs/2026-11-27-lisp-world-design.md) · [ADR 0018](../../adr/0018-lisp-world.md)

## Dependency graph

Arrows point from prerequisites to dependent deliverables. The coordinator releases a node for
integration after its prerequisites are **Finished**. Agents can prepare independent work against
settled interfaces while earlier candidates are under review. The coordinator assigns file scopes
and sequences changes to shared kernel code, the native toolchain and build and test targets.

```mermaid
flowchart TD
    LE00[LE00 OS integration baseline] --> LE01[LE01 Initial bootstrap REPL]
    LE01 --> LE02[LE02 M2 integration]
    LE02 --> LE03[LE03 Seed interpreter and roots]
    LE03 --> LE04[LE04 Logical frames and processes]
    LE04 --> LE05[LE05 Incremental collection]
    LE02 --> LE06[LE06 Native v5 and C32N v5]
    LE06 --> LE07[LE07 Kernel page and pair services]
    LE07 --> LE08[LE08 Kernel trap guard]
    LE07 --> LE09[LE09 Native compiler and self-rebuild]
    LE05 --> LE09
    LE09 --> LE10[LE10 Compiled language and live redefinition]
    LE10 --> LE11[LE11 Conditions and Lisp debugger]
    LE08 --> LE11
    LE11 --> LE12[LE12 World bands and warm boot]
    LE12 --> LE13[LE13 End-to-end verification]
```

## Deliverables and review evidence

| Node | Plan stage and deliverable | Independent checks |
| --- | --- | --- |
| LE00 | [Stage 0](2026-11-27-lisp-world.md#stage-0--recheck-the-os-integration-boundary) · Pin the delivered OS rework used by the first slice. | Verify ADR numbering, C32N v4 selection, kernel v2 page and console APIs, FAT v2 and boot session. Assemble the v4 microprogram and compare occupied words and dispatch entries. Check boot, load and fatal-trap evidence on the pinned base. |
| LE01 | [Stage 1](2026-11-27-lisp-world.md#stage-1--tagged-c-core-and-interpreter) · Ship the initial interpreted `/BIN/LISP` on the pinned base. | Start LISP through the guest shell and exercise MCP input and output. Check dotted pairs, closure capture, arithmetic limits, editing across a line wrap, continued evaluation after an error and return to the shell. Review tag, arena and recursion bounds. |
| LE02 | [Stage 0 follow-on](2026-11-27-lisp-world.md#stage-0--recheck-the-os-integration-boundary) · Carry the bootstrap and Phase 5e kernel contracts onto the M2 baseline. | Build the ELF program through M2's libc link path and boot it from the system disk. Rerun the Lisp and shell probes. Audit proposed `PagesTakeCode`, pair binding and cleanup against M2's calling-program ownership and file-call lifetime. Confirm stable ADR and ISA numbering. |
| LE03 | [Stage 1](2026-11-27-lisp-world.md#stage-1--tagged-c-core-and-interpreter) · Deliver the interpreter operations and temporary-root interface required by the compiler seed. | Exercise literal tag words, malformed reads, lexical and special bindings, argument validation, temporary roots and exhaustion without a partial installation. Run the seed interpreter fixtures. |
| LE04 | [Stage 2](2026-11-27-lisp-world.md#stage-2--safe-points-processes-and-collection) · Deliver heap-held frames and cooperative Lisp processes. | Check safe-point roots, process-local bindings and transfers, deep logical recursion and native stack headroom. Verify another kernel task continues to run. |
| LE05 | [Stage 2](2026-11-27-lisp-world.md#stage-2--safe-points-processes-and-collection) · Deliver a precise, incremental collector. | Retain reachable cycles and closures, reclaim dropped objects, and exercise mutations around root scan, marking and sweep. Measure the worst guest-edge slice and distinguish allocation waiting and missed frame deadlines. |
| LE06 | [Stage 3](2026-11-27-lisp-world.md#stage-3--native-isa-and-kernel-services) · Deliver the proposed native v5 microprogram, C32N header and toolchain support. | Verify `PAIRSET`, pair access, reason 13, old-image behavior, rejection without partial tuple writes and the assembled store budget. Compare exact register and trap effects. |
| LE07 | [Stage 3](2026-11-27-lisp-world.md#stage-3--native-isa-and-kernel-services) · Deliver the v5 kernel context switch, code-page runs and managed pair binding. | Verify context isolation, caller ownership, page accounting, invalid requests, and cleanup and reuse after exit, kill and trap. |
| LE08 | [Stage 3](2026-11-27-lisp-world.md#stage-3--native-isa-and-kernel-services) · Deliver the kernel recovery guard and copied trap record. | Test exact PC and reason matching, invalid registration, one-shot consumption, slot reuse, kernel-lock exclusions, and both guarded and ordinary fatal native faults. |
| LE09 | [Stage 4](2026-11-27-lisp-world.md#stage-4--self-compiled-native-lisp) · Deliver the Lisp compiler, native entry ABI and canonical module emitter. | Boot from the source seed, verify a guest-native compiler, compare B1 and B2 bytes across placements, and run code compiled by B2. Check runtime bridge fixups and memory fit on 16 MiB. |
| LE10 | [Stage 4](2026-11-27-lisp-world.md#stage-4--self-compiled-native-lisp) · Deliver the planned language forms in normal compiled use, including live redefinition. | Exercise macros, multiple values, closures, structs and dispatch. Confirm the next named call sees a new binding and older active frames and captured closures keep their definition. |
| LE11 | [Stage 5](2026-11-27-lisp-world.md#stage-5--conditions-and-the-repl-debugger) · Deliver conditions, restarts, fixed-point operations and the REPL debugger. | Verify cleanup ordering, published Lisp frames after a real guarded divide trap, checked type and divide errors through MCP, restart choice and continued evaluation. Check exact fixed-point boundaries and cardinal values. |
| LE12 | [Stage 6](2026-11-27-lisp-world.md#stage-6--band-save-warm-boot-and-delivery) · Deliver saved world bands and warm boot. | Power-cycle with an exported guest disk. Check warm boot without recompilation, relocation to different pages, sharing, cycles, invalid-file rejection and fallback to the previous slot. |
| LE13 | [Stage 6](2026-11-27-lisp-world.md#stage-6--band-save-warm-boot-and-delivery) · Verify the integrated phase. | Repeat the desktop and MCP workflow, native compiler rebuild, live redefinition, guarded recovery and disk boot. Confirm measured memory and collection budgets and record required repository suites. |

## Handoff and approval

1. The coordinator assigns each deliverable to an implementer agent and a different reviewer
   agent. Record the actual agent IDs, scope, base revision and expected checks. Names on **Pending**
   nodes are planned assignments.
2. The implementer submits a fixed candidate with test results and any known limitations. Identify
   tracked candidates by commit SHA. For an uncommitted candidate, use the SHA-256 of a manifest
   containing the per-file SHA-256 hashes and repository-relative paths in sorted path order.
   The coordinator records **In review**.
3. The reviewer uses an independent session and verifies the named candidate without editing it.
   The verdict is **Approved** or **Changes requested**, with the candidate ID, checks and findings.
   The implementer addresses findings and resubmits a new candidate for independent review.
4. The coordinator matches the accepted candidate to the integrated files, checks its dependencies
   and records the evidence before marking **Finished**. An integration change that affects the
   reviewed behavior returns to review. The coordinator records blockers and releases dependent
   work. Review of a node leaves ADR 0018's owner acceptance as a separate decision.

## Delivery ledger

| Node | State | Implementer agent | Reviewer agent | Evidence or blocker |
| --- | --- | --- | --- | --- |
| LE00 | Finished | `lisp_baseline_implementer` | `lisp_baseline_reviewer` | Approved at `0dd2e77fcd6dc635a3c32bcf66ab61d69d1f2029`. The reviewer booted kernel v2 to the shell, checked native v4 and FAT v2 headers, and independently assembled the 370 non-HALT words and 89 dispatch entries. Stage 0 logs cover the pinned base. |
| LE01 | Finished | `lisp_bootstrap_implementer` | `lisp_bootstrap_reviewer` | The reviewer approved the revised candidate on the LE00 base. The coordinator matched all 14 reviewed files to the workspace and passed `make test`. [Review history](#le01-review-history) |
| LE02 | Finished | `lisp_m2_implementer` | `lisp_m2_reviewer` | Approved on M2 `1b707d3`. The coordinator fast-forwarded the Phase 5e branch and matched all 22 approved files. `make test` passed on the candidate. [Review evidence](#le02-review-evidence) · [M2 PR](https://github.com/myrddian/fantasy-os/pull/15) |
| LE03 | Finished | `lisp_seed_implementer` | `lisp_seed_reviewer` | The 24 approved seed files and the independently approved FAT fixture amendment match the workspace. The integrated `make test` passed. [Review history](#le03-review-history) |
| LE04 | Finished | `lisp_process_implementer` | `lisp_process_reviewer` | The scheduler and its `COND` correction were independently approved and match the workspace. [Review history](#le04-review-history) |
| LE05 | Finished | `lisp_gc_implementer` | `lisp_gc_reviewer` | The reviewer approved revised manifest `cb64575e29e365e8702553e72d6d7e0996504126339e3ee6526f4a572ac30e66`. The 36 files match the workspace. [Review history](#le05-review-history) |
| LE06 | Finished | `lisp_isa_implementer` | `lisp_isa_reviewer` | Approved manifest `9976668418eee45ee6ff2d4f6ad450bc08b5dc97fc778cb3320308fd2a3ecced`. The 35 files match the workspace. `make test` and `make test-desktop` passed. [Review evidence](#le06-review-evidence) |
| LE07 | Finished | `lisp_kernel_implementer` | `lisp_kernel_reviewer` | Approved manifest `7760d8e64ac9811fed95830b9a0467d5281f4a134f9f9e9a6ba07a0662517bf9`. The 25 files match the workspace. [Review evidence](#le07-review-evidence) |
| LE08 | Finished | `lisp_trap_implementer` | `lisp_trap_reviewer` | Approved manifest `1bbcd27e3362b95d685cabadb2034256dbdba95813c591f8c14866adc15ad8db`. The 17 files match the workspace. [Review evidence](#le08-review-evidence) |
| LE09 | Finished | `lisp_compiler_implementer` | `lisp_compiler_reviewer`, `lisp_band_reviewer` | Independent approval on `aeb566508ff6c48c27f4610c6b60627dcfa709f8c1a19c5e3dd11b18b2b6f28f`. The 24 files matched on integration. [Review history](#le09-review-history) |
| LE10 | Finished | `lisp_language_implementer` | `lisp_language_reviewer` | Independent approval on `c3a0f19d65cbc34b86b4491e3eefe72ea1f44b313156c219557c93db85f73fed`. The 65 files matched on integration. [Review history](#le10-review-history) |
| LE11 | Finished | `lisp_debugger_implementer` | `lisp_debugger_reviewer` | Independent approval on `b7fc348db27ca430da656d82b2962c0e6a4262559a9842be444803f3f614ff3d`. The 40 files matched on integration. [Review history](#le11-review-history) |
| LE12 | Finished | `lisp_band_implementer` | `lisp_band_reviewer` | Independent approval on `75adc35abdf99aa99f81bd7013ca714f3849e122723fa2cd8082c7fee372ca4d`. The 25 files matched on integration. [Review history](#le12-review-history) |
| LE13 | Finished | `lisp_delivery_implementer` | `lisp_delivery_reviewer` | Independent approval of the bounded delivery on `73d3a1646d5e795bc73e2668ca2d8d8af44a804da4213caf005dccd1b449c6bc`. The 14 files matched on integration. [Review history](#le13-review-history) · [Verification](2026-11-27-lisp-world-verification.md) |

### LE01 review history

The candidate scope is `Makefile`, `README.md`, `system/lisp/`, `tests/integration/lisp.sh` and
`tests/integration/kernel/shell.sh`, based on the LE00 commit.

- **Changes requested** for manifest `8726714390b183e03d5327596cf53652e90db47a054b1ee01e957c30062ae314`.
  The reviewer verified all 14 file hashes and passed `make -j4 check test-lisp`. An independent MCP
  probe showed that Backspace at a line wrap removed the last character from the input buffer but
  left it visible in the preceding row. The displayed and evaluated forms diverged.
- **Approved** for manifest `9a89e2521ac44ec574d765e68a00326e5a5c05c95e6b3a4e4fbccd4e9b60c249`.
  The revised editor erases the previous row's last cell at a wrap. The reviewer verified all 14
  hashes, passed `make -j4 check test-lisp` in an isolated checkout, and used MCP to exercise
  same-row deletion, wrapping, deletion across two scrolled rows, continued evaluation and exit.

### LE02 integration handoff

- Start from GitHub `main` containing M2. Reconcile the bootstrap edits to `Makefile`, `README.md`
  and `tests/integration/kernel/shell.sh`. Build `LISP.o` with `cons32cc`, use the existing
  `SYSTEM_PROGRAMS` link rule with `build/libc.o`, and put the resulting ELF at `/BIN/LISP`.
- Reconcile the proposed kernel v3 contracts with M2's program-owned page runs and task-local pair
  tuples and trap guards. Check release of runs pinned by a thread's pair binding and lifetime
  during a deferred file call. Carry the resulting contract into LE07 and LE08.

### LE02 review evidence

Approved on GitHub `main` at `1b707d35ebce3281352c599761bcab1a024a8eb4` for manifest SHA-256
`7ee7e008bce3f6eebe28c8a6a410e6c64af03b90d225dc357ae53d48edf4fdad`. The manifest covers the
22 files in `Makefile`, `README.md`, ADR 0018, the Lisp implementation plan and design,
the four Phase 5e specs, `system/lisp/`, the Lisp and shell integration scripts and
`tests/kernel/programs/lisppool.c`.

- The reviewer reproduced the linked ELF byte for byte and matched it to `/BIN/LISP` on the system
  disk. The ELF defines libc startup and the string functions it uses, with kernel calls as its
  only imports. A scratch disk with its libc-free counterpart produced the expected loader error.
- In two independent MCP launches, the reviewer observed the 16-page pair run and the 32-page
  object run on the Lisp program's ownership row. `:quit` restored the entire page pool bitmap
  each time, and the shell and kernel ownership rows stayed unchanged.
- The reviewer checked the proposed `PagesTakeCode` owner lookup, task-local binding and guard
  state, `PagesGive` on a run bound by another thread, and run retention during deferred file
  calls against M2. The review confirmed ADR 0015 for system utilities, ADR 0018 for the proposed
  Lisp world, and C32N v4 boot. An isolated build passed `make check`, `make test-lisp`,
  `make test-kernel` and the direct shell integration test.

### LE03 review history

- **Changes requested** on `9ac0c7580edfa9c197ca5b5338b5352b696ade799f3d0b380cab948f720149e0`.
  The clean seed and arena-pressure suite passed. Independent guest forms found that a keyword
  initializer could mutate an `APPLY` tail into a cycle, hanging a later binding scan. The
  reviewer also reproduced acceptance of a dotted `FUNCTION` designator and `NIL` supplied-p name.
- **Approved** on `b450005a3a59b8b019b1452881f00b9d98fc36201e1f95024364ccd0fddcd431`.
  The reviewer reran a clean `make check test-lisp` and confirmed snapshot stability for
  optional, rest, and keyword binding after input mutation. The guest rejected a cyclic input
  before calling the callee, rejected the malformed forms, and recovered from a default error.
- **Integration fixture approved** by `lisp_trap_reviewer` on
  `c2b1a61ceb177348786e94110238b2009970a564b0851ac8abba547cbb2dcf1c`. The exact FAT root listing
  fixture now expects the packaged `/LISP/` directory. The full integrated test suite passed.

### LE04 review history

- **Changes requested** on `da2f02dfe64ac850912806aad548f951cb896477e3b50b3300368bcdd1087b57`.
  The clean Lisp suite and independent 1,024-frame limit probe passed. Validating a generated
  400-binding parallel `LET` took 11,900 guest milliseconds in one scheduler quantum while
  another Lisp worker waited for a turn.
- **Approved** on `3a563d465762d2b82dadf8a5da9d1003cb5faf5e2d682dd4f927af4ac7ec125f`.
  Resumable validation reduced the measured first quantum to one 10 ms guest timer tick, and
  the peer completed on the next turn. The clean Lisp suite passed its 300-keyword and
  400-binding fixtures. Independent probes also verified process reuse, join-cycle rejection,
  1,024-frame limit recovery, safe invalid native actions, and the seed binding behavior.
- **Integration correction approved** on `9a1cb86fc1708deab5f83921a58a12df3a7d9055c5dc92257909183f2cd7709c`.
  The compiler exposed a `COND` continuation that restarted validation and discarded the
  evaluated test. The correction preserves the evaluation phase. The reviewer independently
  verified clauses with and without body forms, short-circuiting, and malformed-clause recovery.

### LE05 review history

- **Changes requested** on `e3fc576b5c63d7bae28120a7ea779dd6fa94cd3a1c260433626d9b38bc34a108`.
  The clean suite passed. An independent 16 MiB guest probe measured 20,605 edges for a root
  slice and 20,515 for a mark slice when three references into separate arenas were first shaded
  together. The limit is 16,000 edges.
- **Approved** on `cb64575e29e365e8702553e72d6d7e0996504126339e3ee6526f4a572ac30e66`.
  The reviewer reran the original probe with two work items per root and mark slice and measured
  13,790 root and 14,274 mark edges. A separate upper-size buddy probe measured 11,811 sweep
  edges, preserved an allocation made during sweep, and verified empty-arena release. The cadence
  fixture observed 110 virtual frames and zero misses. Clean `make check test-lisp` passed both
  groups in 46.22 seconds of wall time with parallel execution.

### LE06 review evidence

The reviewer independently rebuilt native v1–v4 control stores byte for byte. Native v5
occupies 417 microwords through `0x1A3` and uses 94 dispatch entries. One valid `PAIRSET`
probe took 37 guest edges. At 16 and 32 MiB the reviewer exercised descriptors aliasing live
data stack slots and checked stack operands and tuple fields after rejected descriptors.
The delivered trap frame reported reason 13, and a separate context-switch probe restored
both the pair tuple and interrupt-enable state. The older eight-word context switch fixtures
also produced identical images. Native, compiler, machine, debugger, and MCP suites passed.

### LE07 review evidence

The independently built kernel booted as C32N v5. The reviewer verified that existing shims
and record layouts persist and the two new exports appear in order. Two separate guest runs
checked shared pair pins in three tasks, cross-thread release rejection, tuple restoration
after blocking and kill, stale binding rejection, code-hole reuse and exact pool restoration.
Kernel fixtures covered the deferred M2 file holder and ordinary fatal traps. The independent
Lisp, native, kernel and shell suites passed. The desktop suite verified attach and matched the
Copper frame with the monitor at vblank 99 after the v5 boot timing change.

### LE08 review evidence

The independent kernel, Lisp, boot tooling and sound suites passed. The reviewer confirmed
the calling-program and exact text-address checks, one-shot consumption, task-slot reuse, and
the unchanged fatal path on unmatched faults. An additional guest program recovered from two
actual native divide traps in the same task, kept its pair tuple, and exited without creating
a fatal crash record. The sound regression measures steady playback after the longer boot.

### LE09 review history

- **Changes requested** on `7b09e2226bc10aeebea63639a59ff1eff7f3fdad3479ec8a55574474371de44b`.
  The independent quick suites passed. The reviewer reproduced a malformed `QUOTE` body replacing
  a valid native definition and a C32M string scalar escaping validation after truncation.
- **Approved** on `aeb566508ff6c48c27f4610c6b60627dcfa709f8c1a19c5e3dd11b18b2b6f28f`.
  The second independent reviewer checked the complete manifest against its base, passed the
  seed compiler test, and confirmed the full 16 MiB guest test. The guest produced a 241,700-byte
  B1 in 2,233,550 ms guest time and rebuilt an identical B2 at a different address. The rebuild
  executed 23,854 native calls in 832,520 ms guest time. The function compiled by B2 returned `42`.
  The malformed form retained the existing function and withheld its sibling definition.
  The C32M reader and writer reject invalid raw Unicode scalars before storing or encoding them.

### LE10 review history

- **Changes requested** on `5ad82a0c85cf3274f301b56c231db6e80715e05f91c74976e21b4650f1c54626`.
  The reviewer found that native `DOLIST` performed one body iteration before rejecting an
  improper list. A second probe showed that a called function could not see a proclaimed
  special bound by the native loop. Fast guest suites and the independent reader and data
  probes passed.
- **Approved** on `c3a0f19d65cbc34b86b4491e3eefe72ea1f44b313156c219557c93db85f73fed`.
  Independent guest tests rejected dotted and circular inputs before effects and restored
  proclaimed specials after normal and nonlocal exits from both compiled loops. Live
  redefinition produced `(33 44 33)` for the active worker, named caller, and old capture.
  Structure predicate, typed method, and fallback produced `(T 42 0)`. Clean fast suites passed.

### LE11 review history

- **Changes requested** on `28d6941030cd67269888cf98097886a1330e390875127c61f3fd482c960f0091`.
  The reviewer reached a debugger with two active `ABORT` restarts. Bare `ABORT` selected the
  top-level restart instead of the active inner clause. The same clause was selected correctly
  from `INVOKE-RESTART`. The clean conditions suite, including real divide recovery, passed.
- **Changes requested** on `891ae85b1872604bb38fe2ce78d58ee9b3e8f9fcc32e880d0dab5c4147215278`.
  The reviewer confirmed the inner and default `ABORT` behavior. A second guest probe showed
  that a restart advertised as `|Mixed|` could be invoked from Lisp but rejected at `DEBUG>`.
- **Approved** on `b7fc348db27ca430da656d82b2962c0e6a4262559a9842be444803f3f614ff3d`.
  Independent guest probes exercised the debugger's displayed escaped symbol, the innermost
  named `ABORT` and the default `ABORT`. The conditions, runtime and kernel suites all passed,
  including same-task native divide recovery and the ordinary fatal divide path.

### LE12 review history

- **Changes requested** on `bd6e4a343cb121560aa61cf13667d7e7a0f67be4c623668d105e3d8925fad646`.
  The clean guest band suite passed. A separate cold-world save used the newer file's envelope
  to select a target even though its graph was invalid. The save overwrote the previous usable
  slot. An interruption while writing that slot left both generations unbootable.
- **Approved** on `75adc35abdf99aa99f81bd7013ca714f3849e122723fa2cd8082c7fee372ca4d`.
  The independent clean band suite passed. Replaying the original defective medium preserved A
  byte for byte and recovered A generation 1 after an interrupted B. On a two-slot medium the
  guest wrote A generation 3 and preserved B. Validation left the active pair binding and page
  counts intact. The same 25-file manifest applies over the revised debugger.

### LE13 review history

- **Changes requested** on `2e07fdcc3c0155b5c944970ef029efc6ae753b677e7f343db8377ffe284ac5ee`.
  The initial full suite found two shell assertions that still expected the pre-Lisp root listing.
  The reviewer also requested a persistent desktop launch example and an updated description
  of the fast Lisp suite.
- The reviewer reproduced two slow fixture capacity failures with the larger deployed image.
  The 5 MiB loader check now uses a minimal FAT medium. The CC/LD memory pressure check retains
  the original input sizes and removes unused test programs from its private copy of the disk.
  The corrected slow kernel suite passed. The reviewer also passed independent MCP, device and
  SDL attachment checks.
- The owner directed that the long compiler run should run only when required. The repeated
  production rebuild stopped at 47.081 billion guest clocks without reaching B1. LE09 retains
  its completed self-rebuild evidence. The final verification records which checks cover the
  assembled candidate and leaves the full production rebuild available as an explicit target.
- **Approved** on `73d3a1646d5e795bc73e2668ca2d8d8af44a804da4213caf005dccd1b449c6bc` for the
  bounded delivery. `make -k -j6 test-all` and the independent SDL/MCP rerun passed. The guest
  compiled and redefined native code, recovered a real divide in the same task, recorded a
  separate fatal fault and released its pool pages. A source-free session restored and resaved
  the guest fixture while preserving native functions, object identity and the previous band.
  The final production cold rebuild and same-world roundtrip remain on-demand checks.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
