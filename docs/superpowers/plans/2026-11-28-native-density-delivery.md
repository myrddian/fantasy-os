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
    ND08 --> ND09[ND09 Fetch, dispatch, ABI and snapshots]
    ND08 --> ND10[ND10 Assembler, disassembler, compiler and linkers]
    ND09 --> ND11[ND11 Kernel, Lisp and system disk migration]
    ND10 --> ND11
    ND11 --> ND12[ND12 Packed system measurements and release checks]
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
| ND08 | Reviewed native ISA design and ADR 0024 | `native_profile_implementer` | `native_profile_reviewer` | In design |
| ND09 | Narrow fetch change, packed dispatch, traps, control flow, snapshots and hardware ABI | Pending | Pending | Planned |
| ND10 | Packed assembly and disassembly, C/HolyC32 emission, linking and host debugging | Pending | Pending | Planned |
| ND11 | Kernel, guest Lisp compiler and native modules, new system disk | Pending | Pending | Planned |
| ND12 | Benchmarks, packed system integration and bounded release checks | Pending | Pending | Planned |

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
