<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Native instruction density delivery graph

[Implementation plan](2026-11-28-native-density.md)

```mermaid
flowchart TD
    ND00[ND00 Verify proposal and pin baseline] --> ND01[ND01 Dynamic profiler]
    ND00 --> ND02[ND02 Benchmark workloads and baselines]
    ND01 --> ND02
    ND02 --> ND02R[ND02R Reconcile and profile current main]
    ND02 --> ND03[ND03 Console startup constant]
    ND02 --> ND04[ND04 Stack-resident locals]
    ND02 --> ND05[ND05 Constant division and remainder]
    ND02 --> ND06[ND06 Leaf frames and static inlining]
    ND02 --> ND07[ND07 Profile-guided peepholes]
    ND03 --> ND08[ND08 Packed encoding design and ADR]
    ND04 --> ND04V[ND04V Verify loop stack regions]
    ND02R --> ND04V
    ND04V --> ND04C[ND04C Opt-in frame-coherent local cache]
    ND04C --> ND08
    ND05 --> ND08
    ND05 --> ND02R
    ND06 --> ND08
    ND07 --> ND08
    ND08 --> ND09F[ND09F Packed fetch and dispatch in the C core]
    ND09F --> ND09S[ND09S Control store, hardware ABI and snapshots]
    ND09S --> ND09[ND09 Packed CPU integration and fixture migration]
    ND08 --> ND10A[ND10A Flat assembler and disassembler]
    ND10A --> ND10B[ND10B C and HolyC32 packed emission]
    ND10B --> ND10D[ND10D Host debugger and MCP]
    ND10D --> ND10[ND10 Linkers and toolchain integration]
    ND09S --> ND11K[ND11K Kernel and boot migration]
    ND10B --> ND11K
    ND10B --> ND11L[ND11L Lisp native module and band migration]
    ND11K --> ND11
    ND11L --> ND11
    ND09 --> ND11[ND11 Kernel, Lisp and system disk migration]
    ND10 --> ND11
    ND11 --> ND12[ND12 Packed system measurements and release checks]
    ND09S --> ND13[ND13 Measure one-edge SWAP separately]
    ND12 --> ND14C[ND14C Integrate main's C compiler changes]
    ND12 --> ND14L[ND14L Port main's Lisp continuations to packed v6]
    ND12 --> ND14D[ND14D Integrate disk geometry]
    ND14C --> ND14[ND14 Verify the join and profile Robo-Soccer]
    ND14L --> ND14
    ND14D --> ND14
    ND14 --> ND15[ND15 Integrate and verify the native trainer launcher]
```

The coordinator integrates reviewed candidates and records their source identity and measured
results here. A node moves to **Finished** after an agent distinct from its implementer approves
that candidate. A changed candidate returns to review. Nodes that change guest behavior require
an independent observable check as well as a source review.

| Node | Deliverable | Implementer | Independent reviewer | State |
| --- | --- | --- | --- | --- |
| ND00 | Recheck measurement claims, compatibility, and architectural constraints | `native_facts_auditor` | `native_profile_reviewer` | Finished |
| ND01 | Shared dynamic profiler, monitor file output and MCP tools | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND02 | Deterministic workloads, bench target and recorded baseline | Coordinator | `native_profile_reviewer` | Finished |
| ND02R | Reconcile division lowering with GitHub main and refresh benchmarks | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND03 | Fold the console row width at compilation | `native_facts_auditor` | `native_profile_reviewer` | Finished |
| ND04 | Reuse stack values in straight-line code before carrying locals across loops | `native_facts_auditor` | `native_profile_implementer` | Finished |
| ND04V | Verify pre-layout loop edges, stack effects and cache safety | `loop_verifier_implementer` | `native_profile_reviewer` | Finished |
| ND04C | Carry one frame-coherent local in an opt-in C32N loop | `loop_verifier_implementer` with runtime fixtures by `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND05 | Constant division and remainder | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND06 | Frameless eligible leaf functions and small static inlining | `native_profile_reviewer` | `native_profile_implementer` | Finished |
| ND07 | Measured peephole rules | `native_facts_auditor` | `native_profile_implementer` | Finished |
| ND08 | Reviewed native ISA design and ADR 0024 | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND09F | C17 packed decoder, fetch, IRQ, poison and write invalidation | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND09S | Stock control store, host ABI v14 and machine snapshots v12 | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND09 | Packed CPU integration and retired fixture migration | `native_profile_implementer` with integration fixtures by the coordinator | `native_profile_reviewer` | Finished |
| ND10A | Packed flat assembler, disassembler and image validation | `loop_verifier_implementer` | `native_profile_reviewer` | Finished |
| ND10B | Packed C/HolyC32 compile-all, assembly and ELF emission | `loop_verifier_implementer` | `native_profile_reviewer` | Finished |
| ND10D | Half-word addresses in the debugger, MCP, step-over and traps | `loop_verifier_implementer` with integration fixtures by the coordinator | `native_profile_reviewer` | Finished |
| ND10 | Packed linker, host symbol loading and toolchain integration | `loop_verifier_implementer` | `native_profile_reviewer` | Finished |
| ND11K | Kernel and boot load layout, relocations, shims and trap guards | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND11L | Lisp native code, relocations, compiler caches and saved bands | Coordinator | `native_profile_reviewer` | Finished |
| ND11 | Kernel, guest Lisp compiler and native modules, new system disk | Coordinator | `native_profile_reviewer` | Finished |
| ND12 | Benchmarks, packed system integration and bounded release checks | Coordinator | `native_profile_reviewer` | Finished |
| ND13 | Isolated one-edge SWAP experiment and A/B benchmark | `loop_verifier_implementer` | `native_profile_reviewer` | Finished |
| ND14C | C frame-member lowering and packed compiler integration | `loop_verifier_implementer` | `native_profile_reviewer` | Finished |
| ND14L | Fused Lisp continuations, guest compiler and packed modules | `native_profile_implementer` | `native_profile_reviewer` | Finished |
| ND14D | Disk geometry and the packed kernel and device contracts | Coordinator | `native_profile_reviewer` | Finished |
| ND14 | Joined suite and three-way Robo-Soccer profile | Coordinator | `native_profile_reviewer` | Finished |
| ND15 | GitHub main launcher and packed release validation | Coordinator | `native_profile_reviewer` | Finished |

The base is the 28 November 2026 GitHub `main` commit `f7dc68c`. ND00 independently
reproduced the historical static counts, the current `fib(20)` result and elapsed clocks,
and all 1,230 startup divides. The plan distinguishes that historical mix from the checked-in
benchmark.

ND01 was independently approved with manifest SHA-256
`b17961eb32f35469f931fcaba52966eef254e5e0aa22256097eb216fd6fee166`. The reviewer checked
exact dispatch-edge and opcode oracles, a repeated PC sequence beyond the trace limit,
interrupts, rejected opcodes, divide traps, byte-identical snapshots, reset and restore,
all 256 opcode slots across MCP pages, and the live SDL attach path.

Work resumed at `dae32ad` after the FAT v3 migration. ADR 0023, ABI v13 and snapshot v11
belong to the disk change. The packed proposal uses ADR 0024 and proposes ABI v14 and snapshot
v12. Reverify the profiling changes on the new machine and record measurements against its ROM
and disk geometry. The earlier `f7dc68c` captures remain the historical comparison.

ND01's FAT v3 integration was independently approved at manifest SHA-256
`521af4989326ef2952d50ea992e1b80c155bd4fae7ba2d831e8b0658e2bd37c5`. Reverification covered the
v11 snapshot, reset, native dispatch, trap and IRQ attribution, and live attach. ND02's four
baseline reports reproduced byte for byte before the migration. The refreshed FAT v3 baseline
kept the three bare-metal results and recorded 21,925,991 edges for the Lisp workload.

ND03 removed 1,230 console startup divides. `fib(20)` retained 6,765 and went from 2,024,536 to
1,680,136 edges. On FAT v3 the independently verified COPBLIT fixture samples matching scene
three at blank 169 and scene 13 at blank 199. Its steady cadence remains ten scenes per 30 blanks.

ND05 was independently approved as source tree `f92af90ba75c6760b2e14a395768703094c596ed` on
`dae32ad`. The compiler, linker, buddy and compiler self-check gates passed for that candidate.
The reviewer compared 19,028 signed and unsigned quotient/remainder pairs against volatile
hardware operations. On the same 2,048 iterations, unsigned `/26` improved from 778,568 to
424,056 edges and `%26` to 452,728. Signed `/-26` improved from 796,796 to 489,592 and `%-26`
from 796,776 to 514,168. Divisors lacking the proven reciprocal transform retain native divide.
The unsigned `/2^31` measurement showed a small cycle regression and remains a tuning case.

The first ND04 and ND07 slice reuses a computed destination address on the stack for a
same-array word copy. Its independently approved patch SHA-256 is
`a21305e52558d3b8dc3ee4c4f0de5e94658633f1e84fe60a3a6b77fef97799cb`. The reviewer verified
unchanged memory effects, volatile-index and distinct-base exclusions, and measured speedup.
General loop-carried stack placement still needs liveness at joins and loop exits.

The ND06 `--frameless-leaves` experiment was independently approved at patch SHA-256
`565bdbced32e033c8df2ba1886c8bab37430320990b40769b19703d4a8444307`. Default C32N and ELF
output remain framed. The opt-in fixture saved 5,934 edges across 258 calls, with correct
step-into and step-over, unchanged results and balanced return stacks. Static inlining is
tracked in the same node.

The joined default compiler ran all 306 focused compiler cases and the self-check. On the
FAT v3 workspace, the combined mix used 2,146,949 edges and the Lisp workload 13,092,490 edges.
The measured baselines were 2,730,343 and 21,925,991 respectively. COPBLIT retained its exact
published pixels and snapshot replay at both RAM sizes, with ten publications per 30 blanks.

ND06 also delivered the opt-in `--inline-static-leaves` pass with independent approval at
patch SHA-256 `010a316a417477b31cd4e6c8a7323f42d09a71895edccefd1f6ff449d71ce580`. A histogram
fixture removed 272 calls and saved 13,376 edges. The reviewer separately checked integer
conversion, single evaluation, argument traps and unchanged default output. The first
argument evaluation preserves the caller's observable data-stack position.

The first joined normal run passed `make test` targets and the desktop attach, graphics,
and COPBLIT checks. Its sound desktop fixture still stopped at 48M before the larger disk's
guest finished. The same sound fixture completed at 52,209,228 guest edges with a 64M cap,
preserving the existing `/SOUND.OK` assertion.

The follow-on ND04 design and assembly prototype were independently reviewed. ND04V pins
region entry and incoming edges, the stack-effect worklist and the no-alias provenance guard.
ND04C implements one opt-in coherent cache and verifies stack limits, debugger, IRQ and replay.
The scratch prototype measured 1,873,847 edges on the mix, 12.72% below the joined build, and
used one extra stack word. Its implementation and independent guest approval precede ND08.

The joined checkpoint passed `make test` and `make test-desktop` on `dae32ad` with all staged
compiler slices. The compiler harness passed 309 cases and the compiler self-check produced the
expected `DEADBEEF` halt. Kernel, desktop attach, exact COPBLIT RGB and desktop sound checks
passed. The ordered remaining loop work is ND04V then ND04C, followed by the packed ISA design.

GitHub main at `409dbd6` includes the Lisp media layer and the newer Lisp evaluator and
power-of-two arithmetic paths. The joined source tree
`8148ee60f423691f3eeb996543f6cddd793bc47e` was independently approved. It retains one DIV/MOD
lowering path, main's MUL lowering, and main's regression cases. The reviewer independently
compared regenerated C32N and ELF results with the prior compiler checkpoint, checked the
19,028-pair division oracle, and verified both Lisp media modules in the packaged disk.
The focused suite passed 311 C cases, compiler self-check and guest Lisp media. COPBLIT
matched exact pixels at blank 155, including SDL, and published ten scenes per 30 blanks.
The joined checkpoint then passed the full `make test` suite.

The same host profiler and workload windows measured guest artifacts rebuilt from
`409dbd6` and from the joined tree. Both runs passed their result oracles.

| Workload | GitHub main edges | Joined compiler edges | Edge reduction |
| --- | ---: | ---: | ---: |
| Mix | 2,413,003 | 2,146,949 | 11.03% |
| `fib(20)` | 1,707,196 | 1,680,136 | 1.59% |
| Sound channel | 132,534 | 105,678 | 20.26% |
| Lisp seed list | 5,123,497 | 5,121,658 | 0.04% |

ND04V was independently approved as joined tree
`590667fc7a98c4e3abc25908cd90a7d2b7fe5582`, with patch SHA-256
`f7da279c073fec0575baa3e6ed834226b4657d47a63ad79061494ddab000ac2d`.
`--verify-loop-stacks` reports its proof and eligibility separately and preserves every
output byte. The reviewer exercised malformed joins, a zero-net shuffle with too few
operands, outside branches and static data references, code addends, unreachable preheaders,
and unknown calls. C cases checked initialization, escape, pointer provenance and
break/continue. The verifier selected the mixed workload's inner sort index `j` and declined
the enclosing nested loop and unproven pointer loops. The joined candidate passed the
structure check, focused verifier suite and compiler self-check.

ND04C was independently approved as joined tree
`61cb080970f6d3035b5d4a761fe0bb1d990557a4`. On native v5.1, `--cache-loop-locals` reduced
the mixed workload from 2,146,959 to 1,871,803 edges (12.82%) and `LDL` from 99,618 to 30,573.
Both builds used 16,600 image bytes and executed 22,042 `STL` operations. The result and
final data and return stacks matched. The independent review checked the additional word
at each live cache, unchanged ineligible output, reassembled output, image-capacity fallback,
completed frame stores, and exact snapshot continuation. A separate guest exercised a
timer interrupt, an actual switch to a second stack, return to the precise loop header,
and reason-2 boundaries that match the one-word budget. Its ordered writes, four exit
patterns and frame observations passed, and it saved 256 edges on a 2,302-edge baseline.
The full `make test` suite passed with both loop-stack deliverables and the runtime fixture.

ND08 was independently approved as joined tree
`fce3f645330d988ce453a71823183ca7d99b1ee0`, with patch SHA-256
`b74ad67dcdd2e3d54a2b6d43aba42e48d96db4ddc628beb6bec667944af740cb`.
The review checked alignment and slot timing, fetch error and interrupt ordering, canonical
dispatch and operand lifetime, debugger write invalidation, shims, snapshots, and kernel and
Lisp migration. Adoption of ADR 0024 awaited the packed edge fixtures and workload
measurements.

ND09F was independently approved at patch SHA-256
`00a1e30d192eb50fb9405afbef338bf9553b4f913287c8d3a06295f6c2092763`. The reviewer
built the exact slice as C17 and checked short and long admission edges on both halves,
interrupt priority, poison and odd addresses, MMIO refusal counters, ROM wrap, writable
dispatch and pending prefetch invalidation. The partial implementation uses handwritten
control words. ABI, stock control store and snapshot integration remain in ND09.

ND10A was independently approved at patch SHA-256
`73d9c340f002f03c543f63cac62ac0d237b90bb804ad9be85d96f202210fc24d`. All 15 native
and assembler tests passed in an independent rebuild. Review covered cascade relaxation
and boundary displacements, aligned word data, stale images and byte-exact reassembly
of 9,646 slots in 52 raw images. The two decoders each matched the independent oracle
for all 65,536 headers at three byte addresses. The coordinator passed bytes emitted by
the assembler to the packed C core and observed dispatch at PCs 0, 6, 8, 10 and 14 and
the expected halt value `0x12345677`.

ND09S was independently approved on joined tree
`ce9b83b8ce9a95815f0117ca6e8ed15650d4d74d`. The stock C32U v3 verified both packed
`CALL` forms and `CALLI`, a false long `JZ`, and the exact upper-slot block restart after
an interrupt and `IRET`. Machine snapshot v12 replayed byte for byte with a long operand
latched. The reviewer also rejected eleven malformed CPU snapshot mutations without
changing state. The coordinator's 64 `DUP`/`DROP` pairs used 256 clocks on v5.1 and 128 on
v6, with the same result and dispatch count.

ND10B was independently approved at corrected patch SHA-256
`6e65e5af7b2b1c8738b1ccb6ef02ad850441c21ec5299a2f113e6ba8d57f94fd`. The review checked
byte-exact assembly reassembly, dense switch data and relocations at both half-word residues.
Forced-short numeric control transfers work in flat images. Relocatable ELF requires a
long absolute target for those instructions. The joined packed compiler self-check halted
with the expected `DEADBEEF` result.

ND09 was independently approved at joined tree `5802d00d0aae06ef8236b92ed66813a2191a8a71`.
The joined gates passed the C components, 127 machine tests, exact block timings, monitor,
MCP and SDL desktop build. The migrated fixtures retain successful HALT with unconsumed
prefetch poison and verify that a rejected next slot cannot repeat the preceding microword.

ND10D was independently approved at patch SHA-256
`56bc8caa2ffb4dd9d99bfa2984d2208bb9f5fce8bc20a68ebe83adf2c923dea4`. Both call widths and a
real trap into an upper slot passed step-over. The host fixture check verified an upper
slot breakpoint, odd address rejection, exact profiler results and the packed trap frame.

ND10's C ELF linkers were independently approved at patch `6317580b`, and the host symbol
reader at `7b9c9169`. Exact ELF probes checked both text patch alignments, word-aligned
data, direct and merged linking, and agreement about valid text symbols and transfers.
All 305 compiler cases passed on the packed monitor. The independent debugger fixture
review approved `a85cb8a8` with the real kernel, trapped execution and upper-slot controls.

ND11K was independently approved at feature and closure patches `b7b623f7` and
`2fd50402`. The closure requires a function entry at a validated text start and applies
the same relocation rules in the guest loader as the host linker. An independently
reviewed packed timer reaches the exact deadline across wraparound at both code placements.
The 35- and 37-edge far paths were measured, and both snapshots replayed pending alarms.

ND11L was independently approved at patch `9b7b8c14`. The reviewer validated emitted
short operands, both byte relocation offsets, entry alignment, and rejection before page
allocation. Both installation paths validate before acquiring code pages and publish
only after the prerequisites. Actual guest-compiled Lisp used both packaged media modules
on the rebuilt v6 disk. Full saved-world and desktop checks run under ND11 and ND12.

The independent packed benchmark review used the post-PR #22 compiler checkpoint
`451091c` and the unified v6 disk. The workloads kept their result oracles. The Lisp
measurement starts at the same warmed evaluator boundary and returns 120.

| Workload | v5.1 edges | Packed v6 edges | Edge reduction | v5.1 / v6 image bytes |
| --- | ---: | ---: | ---: | ---: |
| Mix | 2,146,949 | 1,373,261 | 36.04% | 16,600 / 5,720 |
| `fib(20)` | 1,680,136 | 1,394,884 | 16.98% | 15,332 / 5,228 |
| Sound channel | 105,678 | 71,546 | 32.30% | 15,816 / 5,432 |
| Lisp seed list | 5,121,658 | 3,751,923 | 26.74% | — |

The v6 saved-world run restored FAT generations and shared captures, decoded packed
relocations, and passed cold and interrupted fallback. Its collector completed 5,425
slices at a maximum 7,349 edges while a peer received 44 frames with zero misses.
COPBLIT preserved both measured scene checksums and the SDL match. It published 15
scenes per 30 vblanks in each mature window with zero dropped frames and replayed its
snapshots at 16 and 32 MiB. Packed boot and guest compiler startup checks use measured
readiness windows. The benchmark table records work after those startup windows.

The packed guard now checks the current owner's actual instruction boundaries. The Lisp
native-divide scenario was still validating them at 22 million edges after submission
and reached its recovery prompt by 26 million. The normal and nested recoveries and the
native retry preserve the original task, restart value, unwind behavior and crash state.
The packed kernel checkpoint passed all 88 cases and retained byte-exact FAT replay.

ND11's integrated kernel, Lisp and disk candidate received independent approval after the
full kernel, seed compiler, runtime, conditions, media and saved-world runs. The desktop
session returned the page pool from 447 pages to its original 21 after Lisp exit. From
a source-free disk it restored generation 2, returned 73 and the captured closure's 42,
preserved shared objects, and saved generation 3. The separately reviewed AV fixture
saved and restored generation 4 with 10 packed native entry points and 70 typed
long-operand relocations. Warm monitor and SDL frames matched byte for byte and the
WAV had 218,454 active frames with distinct left and right samples.

ND12 independently approved staged source tree `55ca26368fee061eb9638a6eb17c826abee183ef`
before the final ledger and ADR wording. The normal suite ran 305 compiler cases, 83 linker
cases and the compiler, linker and make self-checks. The slow kernel scripts passed using the
same packed runtime and system artifacts. They checked guest toolchain byte parity, memory
exhaustion, and simultaneous compiler and linker tasks with 64 pages each. The complete desktop
checks passed in scoped runs, including all eight desktop unit tests, local-socket attach,
graphics and sound. Validation used the saved-world route for Lisp and the compiler self-check.

ND13's separate exchange experiment was independently approved at patch SHA-256
`72fe0843087ed580d7633799387fe1abd4d39bd633eafe8a8b004ff2073c846b`.
Cached exchange, underflow, fills, interrupt handoff and pending exchange snapshots
passed. The identical packed mix image ran 572,047 dispatches and returned
`CBA6B6C8` in both variants. Its 34,393 stock exchanges used 103,179 edges. The
experiment used 34,393 edges for those exchanges and brought the total from
1,373,261 to 1,304,475 edges (5.01%). The stock v6 build uses the three-edge handler.
The experimental destination is a new control word that the stock reader rejects.
Selecting it later requires a decision on the control image and snapshot markers.

ND14 joins GitHub main `9dd9de6` with packed v6 `342a575`. The independent reviewer
approved the C frame-member changes and constant-division reconciliation at patch
`7584cfe8`, and the fused Lisp continuations, bridge validation and byte relocations
at `38f7ccc1`. The joined kernel restored the previous packed AV world and resumed
graphics and sound. The disk work passed the device checks, FSCK and byte-exact FAT
replay. Formatting the 32 MiB image still produced the same bytes.

The normal run passed 307 compiler cases and 83 linker cases, its self-checks, packed
media and the warm saved-world suite. The BIGCLEAR fixture needed a larger working
set for its original three-tick bound. The independent review confirmed its old
64 KiB clear fell below the threshold and approved patch `9501bdfd`. Both kernel
targets passed after the 1 MiB fixture was installed, including all 88 checkpoint cases.
The independently reviewed [Robo-Soccer comparison](../../research/robo-soccer-performance.md#packed-v6-with-the-main-compiler-changes)
reports the three builds side by side.

ND15 joins `b6a778e` (PR #25). Independent review approved patch `7948ae80`,
including the debugger fast path and native launcher. The ordinary pack command
produced a 20,648-byte C32M v2 trainer for ISA v6 with all eleven definitions.
The default game loaded it, reached the native dispatcher, published seven
training scenes, and produced stereo audio. Quitting returned to the shell with
exit zero. The full `make test-all` suite passed on the integrated build.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
