# SSA optimisation tactics after phase 2

**Recommendation.** Keep SSA opt-in for now. The first follow-up should be a small change to
the kernel’s delay predicate. It reversed the seven-clock near-expiry regression in a
same-source trial and preserved the four-workload result. For the compiler, prioritise closing a dead suffix before a call whose successors all
return. A one-function trial eliminated the short-console spill regression with no change
to complete-console clocks. The ADD self-update trial provides a separate speed candidate. Keep automatic inlining separately selectable.

Astra and Sol analysed the accepted 4,000-clock kernel independently and cross-checked each
other’s proposals. All candidate builds in this study were isolated experiments. The
[close-out report](ssa-phase2-closeout.md) gives the shipping baseline, test results and
workload boundaries.

## 1. Put the positive delay range first

In the measured near-expiry path, replacing the four redundant `&ticks` addresses in the
scheduler had already improved the periodic tick. No scheduler tick executes between the
alarm request sample and programming Timer 1. In that interval, SSA spent five more clocks
in `sleep` and eight more in `refresh_alarm`, offset by six saved elsewhere. In the unpadded
trace, `sleep` materialised the half-range constant three times, and `refresh_alarm`
materialised `&alarms` five times versus two on normal. The shared loads still have to execute.

The candidate orders the existing cases in `kernel/timing/alarms.c` so the common path uses
one unsigned range check. For a 32-bit delay `d`, `d - 1u < 0x7fffffffu` recognises exactly
1 through `0x7fffffffu`. In that range the existing non-idle task check controls queuing and
scheduling. Zero succeeds without queuing. Exactly half-range is invalid. Above half-range a
relative delay is invalid and an absolute deadline has passed. The two reviewers checked that
the task-ID read, clock sample, queue operations and device accesses retain their conditions
and order.

| Observation | Normal baseline | Normal trial | SSA baseline | SSA trial |
| --- | ---: | ---: | ---: | ---: |
| Near-expiry lateness, two fetch alignments | 38 / 39 | 12 / 13 | 45 / 46 | **9 / 10** |
| Final sample to timer-period store | 22 | 22 | 22 | 22 |
| Four fixed workloads, clocks | 117,752,971 | 117,752,804 | 115,729,451 | 115,730,478 |
| Fixed console, clocks | 1,052,957,220 | 1,052,957,196 | 1,040,637,338 | 1,040,637,338 |
| Fixed console, physical words spilled | 40,540 | 39,988 | 29,301 | 29,151 |
| Fixed console, longest masked span | 7,022 | 7,022 | 6,897 | 6,897 |
| REPL, estimated words spilled | 4,751 | 4,744 | 2,511 | 2,509 |
| Guest CC, estimated words spilled | 636 | 619 | 378 | 379 |

Only the alarm translation changed. The independently rebuilt images reproduced both timer
alignments and the timing tests, including three pending alarms across snapshot restore.
The trial fixed the measured near-expiry case while changing the four-workload SSA total by 1,027 clocks,
about 0.001%. Before adopting it, cover zero, one, half-range minus one, half-range,
half-range plus one and the maximum delay for relative and absolute requests, including
wraparound and an idle caller. Use predicate tests for delays too long to wait out. Re-run
both timer layouts and the FIFO/interrupt bounds on ordinary and debug-frame kernels.

## 2. Close a dead slot suffix before a call whose successors all return

Sol built a counterfactual from the final SSA console image. Six dead words in
`cons32_putc` were normally dropped at a common return. The experiment moved the six
drops just before the zero-argument `kernel_unlock` call. All three incoming paths enter
before the drops. Both successors only finish the function. The shared repaint flag is still
read once after unlocking and the conditional call to `vcon_settle` stays in place. Astra
checked the branch destinations, stack effect and return paths. Code size and fetch parity
are identical in the two images.

| Exact hardware measurement | Current SSA | Six drops moved | Normal reference |
| --- | ---: | ---: | ---: |
| First 60M edges, spills / fills | 280 / 254 | **196 / 170** | 201 / 171 |
| First 60M edges, switch flushes | 34 | 34 | 29 |
| Full console, clocks | 1,040,637,338 | **1,040,637,338** | 1,052,957,220 |
| Full console, spills / fills | 29,301 / 29,299 | **28,621 / 28,618** | 40,540 / 40,523 |

This directly tests the owner's spill tie-break. Switch count was identical in the short
window, and the full script saved 680 spills with an exact clock tie. The standalone bench’s
largest phase-reported masked span moved from 6,295 to 6,307 clocks. The experiment moves
work inside a locked interval, so we independently replayed the full window. Its longest masked span remained 6,897 clocks.

Extend `compiler/ssa_open.c` to prove a contiguous suffix dead across a single-entry
returning region. Each entry must close the suffix exactly once, at a checked depth, before
call arguments obscure it. All outgoing edges must agree on the new layout. Reject live
edge parameters, copy sources, alternate entries, pending temporaries and context observers.
Verify both outcomes of the repaint test, interruption/resumption, debug frames, direct and
indirect calls and near-depth limits. The measured change is specific to one function in a
test image. A general lowering still needs both suites and new differential seeds.

## 3. Remove a redundant stack copy during an ADD self-update

On the symbolic stack `s, x`, the emitted sequence `DUP; LIT k; ADD; PUT 1` leaves
`s, x+k`. The shorter `LIT k; ADD` has the same value, operand order and final depth, and
uses one less temporary word. Astra tested it on the volatile increment in the console
benchmark. That phase went from 647,407 to 607,409 clocks versus 607,787 on normal. All
loads and stores remained. Sol checked the algebra and the instruction boundaries.
An alternate padding trial also removed almost all of the regression, so the observed
40,000 clocks cannot all be credited to the removed instructions.

A separate whole-system trial applied the ADD rule in every SSA translation and rebuilt
normal from the same compiler source. This isolates the benchmark-function result from
the consequences of changing code layout across the system.

| Observation | Current SSA | ADD trial SSA |
| --- | ---: | ---: |
| Four fixed workloads, clocks | 115,729,451 | **115,365,182** |
| Boot, clocks | 12,526,646 | 12,346,680 |
| DUEL parse, clocks | 5,449,649 | 5,446,268 |
| REPL, clocks / estimated spills | 30,009,987 / 2,511 | 29,877,740 / 2,466 |
| Guest CC, clocks / estimated spills | 67,743,169 / 378 | 67,694,494 / **429** |
| Fixed console, clocks / physical spills | 1,040,637,338 / 29,301 | 1,040,157,752 / 29,204 |
| First 60M edges, physical spills | 280 | 276 |
| Fixed console, longest masked span | 6,897 | 6,307 |
| Timer lateness, two fetch alignments | 45 / 46 | 45 / 46 |

The four-workload gain is 364,269 clocks (0.31%) against shipping SSA, or 2.05% versus the
matched normal trial at 117,780,967 clocks. The new compiler sources also change the guest CC
payload. The extra 51 guest-compiler spills warrant a per-PC and layout sweep before
enabling the rule. The trial passed 14,400 additional guest runs against the host oracle,
using seeds 819000–819399 for each of six generators and six compiler configurations.

The scratch matcher accepted an emitted LIT. For a production rule, start with an immediate literal, ordinary ADD and near `PUT 1`.
Preserve labels, fixed operations, relocations and effect boundaries. Re-run both timing
layouts, the standard suites and the spill windows. This pattern leaves the written value
on top. The more general `PUT; PICK` case below can also leave a live copy deeper in the stack.

## 4. Retain a value that the next operation consumes

Across boot, DUEL parsing, REPL and guest CC, Sol counted 279,074 executions of adjacent
`PUT n; PICK n-1` pairs under SSA, costing 568,192 clocks. Normal emitted 50 executions
costing 100 clocks. The count excludes known interior branch targets and requires matching
dispatch counts. Even removing every matched pair for free would recover at most 0.49%
of the four-workload SSA total from those two instructions.

In the final Lisp image, the first pair at `lisp_gc_shade+0x22` executed 33,455 times on
the REPL. The two matching sites in the function executed 50,876 times for 101,753 pair
clocks. A put writes a potentially live slot. Deleting the pair from packed code would
discard that write. Prototype this in the SSA scheduler while value identities, last uses
and edge arguments are still available. Start with a block-local consumer, prove where the
value must remain available, then choose whether the next use can take it from the stack.

Measure executed pairs, replacement shuffles, maximum temporary depth and physical traffic.
Reject a candidate that introduces a far access, increases relevant spill traffic for a gain
inside the 1.5% measurement band, or changes an effectful operation. Exercise live-out
parameters, parallel-copy cycles, noncommutative operands, duplicate uses, frame/slot aliases
and depths 61–63. Re-run the six differential generators before accepting new emission.

## 5. Target costly frame traffic without broad fallback

| Console phase | What the final PC trace accounts for | Experiment |
| --- | --- | --- |
| Ctrl+Alt+F1, no graphics owner | +85,878 wall clocks on SSA. WAITIRQ alone rises by 86,303. The rest of the phase is 425 clocks faster. | Keep wall time for user latency and subtract WAITIRQ when comparing emitted work. |
| Idle handlers | The benchmark itself runs 20,000 volatile increments. `bench_idle` takes 40,006 more clocks, largely explained by fetch parity and memory operations. No physical spills on either path. | Sweep both code alignments while retaining every volatile access. |
| Forty calls to print 40 characters | The phase rises from 295,420 to 311,248 clocks. `vcon_write` adds 17,500 clocks. Its frame-load clocks rise from 160 to 23,360, and frame-store clocks from 1,200 to 5,400. No physical spills in this phase. | Compare alternate placement for the high-traffic loop before broadening the guard. |

Selecting normal output for `vcon_write` alone brought the 40-character phase to 7,343
clocks per call, versus 7,781 on SSA and 7,385 on normal. The fixed script improved by
800,000 clocks and 207 physical spills, reaching 1,039,837,338 clocks and 29,094 spills.
The masked maximum increased from 6,897 to 7,151 clocks. The first 60M edges still spilled
268 words. Selecting normal for the entire grid translation instead produced 29,340 full-script
spills, up from 29,301. A future selector should identify a hot loop where normal eliminates
frame traffic. Use the alternative emission and measured loop costs, and recheck layout,
interrupt masking and the REPL. Hard-coding either a function or a translation unit would
miss the difference between these outcomes.

The first 60 million edges are a genuine local regression and a poor estimator for the
whole script. A fresh hardware-transfer count took 201 words on normal and 280 on SSA. The
historical depth estimator reports 285 on SSA. The larger count includes five apparent
spills from replacing the stack context.

| Boundary | Normal actual spills / SPILL instructions | SSA actual spills / SPILL instructions | Words per SPILL, normal / SSA |
| --- | ---: | ---: | ---: |
| First 60M edges, from reset | 201 / 29 | 280 / 34 | 6.93 / 8.24 |
| Entire fixed console script | 40,540 / 5,503 | 29,301 / 5,413 | 7.37 / 5.41 |

About 35 of the 79 extra early words correspond to the five extra switches at normal mean
depth. About 44 remain from the differing switch depths and mix. The shadow-stack replay
attributes two held words per switch to `Schedule` itself under either backend in the early
window. Among callers the SSA differences include `cons32_putc` +26, `bench_resizes` +22,
`printer` +14 and `bench_resize` +9. Investigate caller last use at those switches. Keep
the print phase’s RAM frame traffic and the users of the data-stack buffer as separate
measurements.

## Lower-priority experiments

- **Branch layout.** `LIT 0; EQ; JZ` consumed 2,081,344 clocks in the first two instructions
  on SSA versus 2,112,619 on normal. A simple test for a following jump with both targets in
  the same routine found only 3,603 SSA executions and 13,192 pair clocks. A profitable general
  rewrite would need block edge counts and a layout that pays for any extra jumps, edge copies
  or longer encodings. The gross two-million-clock count is shared by both backends.
- **Automatic inlining.** It helps boot and guest compilation but raises both REPL time and
  spills. On SSA the REPL went from 2,511 to 2,893 estimated spills, and on normal from 4,751
  to 9,879. Attribute the change to individual expansion sites and collector work, then trial
  one exclusion or growth-cost adjustment at a time with identical inputs and layout sweeps.
- **Long addresses.** Region-scoped reuse of the address of `alarms` is a compiler opportunity
  distinct from the timer predicate. Preserve every qualified load and store. Charge the
  slot across calls, loop exits and joins, and verify both short-queue and loaded-queue cases.
  The earlier global literal-holding policy increased spills. The fixed-work spill gate
  applies to any replacement.

The timer-predicate and six-DROP experiments resolve different observations on separate
images. Their gains cannot be added. To make the next default decision, measure the general
slot-closing implementation and the timer change alone and together against matching normal
images. Prefer the narrower policy if clocks tie and it spills fewer words. Keep the existing 8,295-clock latency bound.
The boot/guest-CC loader overrun is already present with both backends and remains a
separate kernel issue.
