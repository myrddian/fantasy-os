<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# SSA optimisation tactics after phase 2

**Implemented.** SSA now closes dead slots across returning branches and performs immediate ADD
updates in place. The kernel uses the positive-delay fast path and programs exact far deadlines
with or without debug frames. The [allocator follow-up](#verified-allocator-follow-up) gives
the measurements after merging main and fixing the REPL interrupt overrun. The
[integrated results](#integrated-results) record the original ADD decision.

The following five sections record the original paired trials against `652a7f3`. Their individual
measurements describe those experiments. The [phase 2 close-out](ssa-phase2-closeout.md) gives the
earlier shipping baseline and workload boundaries.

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

## Integrated results

The owner selected the ADD rewrite on the opt-in SSA path. Automatic inlining remains a separate
opt-in. The following images use the same corrected source, kernel build number 109 and native v6
microcode. The four fixed jobs total **115,446,897 clocks on SSA and 117,877,024 on normal**, a
**2.06%** reduction. Against the preceding SSA revision at the same build number, the four jobs
save 282,554 clocks (0.24%). The complete console takes 320,342 more clocks (0.031%) and spills
275 fewer words.

| Window | Normal clocks | SSA clocks | Normal spills / fills | SSA spills / fills | Longest masked, normal / SSA |
| --- | ---: | ---: | ---: | ---: | ---: |
| Loader boot to first check | 12,754,446 | 12,344,332 | 13 / 0 | 10 / 0 | 3,183 / 3,053 |
| DUEL ELF parse | 5,528,386 | 5,445,860 | 0 / 0 | 0 / 0 | 1,642 / 1,550 |
| Lisp REPL form | 31,139,990 | 29,869,984 | 4,742 / 4,741 | 1,839 / 1,836 | 6,703 / 6,543 |
| Guest CC compiling hello.c | 68,454,202 | 67,786,721 | 582 / 581 | 378 / 378 | 63,210 / 62,861 |
| Boot from reset, 16M edges | 15,893,381 | 15,884,180 | 49 / 28 | 31 / 15 | 12,563 / 12,050 |
| Console from reset, 60M edges | 59,999,961 | 59,999,961 | 192 / 162 | 201 / 180 | 5,273 / 5,154 |
| Console, phase 1 through halt | 1,052,957,196 | 1,040,957,680 | 39,988 / 39,967 | 29,026 / 29,024 | 7,022 / 6,907 |

The profiler sampled the hardware data-stack buffer before and after each advancing edge.
On an edge with no instruction retirement, a decrease counts words written to RAM and an
increase counts words read from RAM. The console bench uses the same
[stack transfer counter](../../tools/consolebench/stack_traffic.odin). Program data and frame
loads have their own instruction counts. The complete console uses the standalone phase marker
and halt. The other windows use the study profiler’s dispatched-clock count. The first 60M
console edges include 35 switches on SSA and 29 on normal. Across the whole script, 5,412 SSA
switches and 5,501 normal switches execute.

### Isolated changes and the ADD decision

| SSA change | Four fixed jobs, clocks | REPL spills | First 60M console spills | Complete console spills | Guest CC spills |
| --- | ---: | ---: | ---: | ---: | ---: |
| Preceding SSA | 115,729,451 | 2,511 | 280 | 29,301 | 377 |
| Delay predicate alone | 115,730,478 | 2,509 | 280 | 29,151 | 378 |
| Returning-tail close alone | 115,703,641 | 1,861 | 196 | 29,065 | 407 |
| Immediate ADD alone | 115,365,250 | 2,466 | 276 | 29,204 | 429 |
| Integrated, with ADD disabled | 115,809,340 | 1,854 | 200 | 28,830 | 377 |
| Integrated, selected | 115,446,897 | 1,839 | 201 | 29,026 | 378 |

Closing alone emits six drops ahead of `kernel_unlock` in the production console. The complete
script saves 236 physical spills and 41 clocks relative to the previous SSA. Timing and spills
vary when changes are combined. In particular, enabling ADD on the corrected compiler saves
362,443 fixed-workload clocks and 15 REPL spills. It adds 196 spills over the full console (the
same 5,412 switches), one spill in the first 60M console edges and one in guest CC. The owner
chose the fixed-workload speed gain for SSA. A backedge-only ADD prototype gave up part of the
speed gain and increased full-console traffic relative to the unrestricted immediate rule.

On the original SSA build, adding the immediate rule alone increased guest CC from 377 to 429
physical spills. Of these, 16 and 66 respectively were flushed by explicit SPILL instructions.
Moving an uncalled pad ahead of the guest compiler produced 377–380 baseline spills and 429–438
with ADD. On the integrated compiler, ADD on and off both execute three explicit SPILL
instructions covering 15 words. A four-placement sweep of the corrected guest compiler produced
376–379 spills with ADD and 368–378 without it. The earlier increase in scheduler traffic was
specific to that build.

### Timer and interrupt verification

Near-expiry lateness fell from 45/46 clocks on the preceding SSA to **9/10**, and from 38/39 to
**12/13** on normal. The final sample-to-period-one store takes 22 clocks in both layouts.
Ordinary timer entry alignments take 20/21 clocks to program a far deadline. Physical frames
reverse them to 21/20. Both hit the exact target. The compiler defines `__CONS32_FRAMES__` for a
requested physical frame so the calibrated leaf selects its correction before sampling. Ordinary
timer objects retain their original machine code. The standard timing test now covers both
prologues at both fetch alignments and verifies alarm replay, event ordering and cancellation.

A VBlank can wake a disposable waiter before its parent inspects the task. The cancellation
fixture now masks that one IRQ source until the blocked child is killed. It then restores delivery
and checks that two surviving waiters wake and the killed child never resumes. Whole-system debug
frames gave lateness of 87/86 clocks on SSA and 81/80 on normal. The whole-console masked maximum
was 7,339 clocks on debug SSA and 7,223 on debug normal. The corresponding REPL maxima were 7,774
and 7,788. Both workloads stay below 8,295. System boot and the guest compiler loader still exceed
that bound on both backends.

### How the changes affect execution

- The positive half-range check in `sleep` keeps the non-idle, positive-delay case on the short
  path. The regression fixture exercises relative and absolute delays for two task IDs, including
  zero, one, both sides of the half-range and a low-word wrap.
- The SSA lowerer follows at most 32 forward blocks from a call. Every non-root predecessor must
  be inside the region, every leaf must return, and all successors inherit the same remaining slot
  depth. Reads and writes both keep a slot live. The pass declines value-parameter copies, split
  edges, jump tables and back edges. It drops only at a step with no temporary above the slots. In
  `cons32_putc` six drops now precede the call to `kernel_unlock`. The repaint flag is still
  loaded after the call.
- The ADD rewrite consumes an immediate and the existing top word in place. It removes one `DUP`
  and one `PUT 1` while retaining the full-width ADD. Labels, relocations, effectful and fixed
  instructions stop the match.
- A differential program exposed a wrong result in the previous ordinary compiler. A loop could
  jump to the second of two adjacent labels. Testing only the first label’s stack depth made the
  back edge appear unreachable, so load reuse kept the old pointer after its index changed. The
  value pass now consults CFG reachability for predecessor decisions. The retained test returns 11
  with the original loop and pointer updates.

### Experiments left out of the compiler

The block-local retained-value trial checked exact operand identities, remaining uses and exit
liveness. Only 16 static sites qualified across 487 builds. The hot `lisp_gc_shade` writes are
live into a successor. A targeted guest saved two clocks per eligible case through depth 62, but
only one eligible triple ran in the four study workloads. Their combined change was 4,618 clocks
(0.004%). The existing scheduling rule remains in use.

The trial loop selector found one additional function, `vcon_write`, among 402 system translation
units. On the final sources it saved 800,000 full-console clocks and 151 physical spills, but
increased early-console spills from 201 to 209 and the four-workload total by 6,401 clocks. On an
alternate timer layout, it increased full-console spills from 28,944 to 29,046. The two-byte-store
criterion did not predict the direction across image layouts. The existing guard stays in place.

An inliner growth-budget trial charged for the caller’s existing frame. With automatic inlining
throughout the system it cut selected Lisp sites from 142 to 59 and reduced REPL spills from 2,906
to 2,317 across the unpadded build. Three layout pads reproduced the direction. With automatic
inlining confined to the Lisp executable, it *added* 57 spills for a clock difference inside 1.5%.
Automatic inlining and the original growth policy remain opt-in.

On the final four fixed jobs, scanning for `LIT 0; EQ; JZ` followed by a same-function jump found
3,612 dynamic executions. The literal and comparison together cost 13,228 clocks, at most 0.012%
of the SSA total even before pricing changed jumps, edge copies and fetch slots. The gross figure
for the literal and comparison across all such zero tests was 2,079,010 clocks. Requiring short
replacement branches and checking interior direct entries left 13,183 clocks. Inverting one
`check_symbols` branch in a scratch image with every other address fixed reduced DUEL parse by
2,735 clocks (0.050%). A broader terminal-arm screen found 689,499 gross clocks. Moving those
arms would need proofs for alternate entries, stack depth and edge copies, plus branch-frequency
data to price the new layout.

In the final timer fixture, `refresh_alarm` materialised `&alarms` once for an empty queue on
both backends. An unexpired head took five address literals on SSA and two on normal, with five
fresh shared reads on each. Every SSA literal in that path cost one clock at its own PC. A
retained slot would still need a stack access and would live longer. None of the four fixed
jobs or the full console entered this function. There is no measured fixed-work saving to
justify holding its address across calls.

### Verification

The standalone SSA component tests passed under ASan and UBSan. A separate 64-input guest checked
the returning-region proof across joins, an outside entry, a computed switch and volatile call
ordering. The selected compiler passed 28,800 guest executions against the host result across six
configurations. Each of six generators contributed seeds 823000–823399 and 824000–824399. The
first range includes the normal-compiler regression. The ADD and close-only development slices
also passed independent 14,400-run cohorts.
Both clean builds passed `make test` and `make -k test-all`, including compiler self-checks,
707 compiler harness checks per mode and desktop integration. The separate self-host proof
was outside the requested standard suites.

## Main integration rerun

The local merge of `5998179` (main) into `8d89bb5` (codegen-ssa) was measured with kernel build
number 111. The workloads and input boundaries match the earlier table. This run rebuilt the host
simulator, profiler, kernel, guest compiler and Lisp executable from the integrated sources.

| Window | Normal clocks | SSA clocks | Normal spills / fills | SSA spills / fills | Longest masked, normal / SSA |
| --- | ---: | ---: | ---: | ---: | ---: |
| Loader boot to first check | 12,986,655 | 12,570,254 | 13 / 0 | 10 / 0 | 3,183 / 3,053 |
| DUEL ELF parse | 5,954,614 | 5,850,840 | 0 / 0 | 0 / 0 | 1,647 / 1,564 |
| Lisp REPL form | 26,109,986 | 25,349,990 | 5,924 / 5,922 | 1,785 / 1,784 | 6,703 / 6,543 |
| Guest CC compiling hello.c | 68,675,963 | 67,949,989 | 583 / 582 | 397 / 401 | 64,881 / 62,855 |
| Boot from reset, 16M edges | 15,941,287 | 15,909,213 | 49 / 28 | 30 / 14 | 12,563 / 12,050 |
| Console from reset, 60M edges | 59,999,958 | 59,999,960 | 185 / 154 | 187 / 166 | 5,264 / 5,168 |
| Console, phase 1 through halt | 1,053,597,811 | 1,052,317,709 | 40,021 / 40,008 | 29,763 / 29,758 | 7,023 / 6,921 |

Across the four fixed jobs, SSA takes 111,721,073 clocks against 113,727,218 on normal (1.76%
fewer). The preceding comparison was 2.06%. The integrated main includes Lisp runtime and
compiler changes, so the two percentages compare different guest programs. Enabling the immediate
ADD rewrite within SSA saves 357,469 clocks across those jobs and 12 REPL spills. It adds 38
guest-compiler spills and 395 full-console spills. Without the rewrite the complete console took
1,046,077,871 clocks and spilled 29,368 words. The selected rewrite stays enabled with `--ssa`.

Near-expiry lateness remains 9/10 clocks on SSA and 12/13 on normal. With whole-system debug
frames the longest console spans were 7,348 and 8,037 clocks respectively. The debug-frame REPL
reached **9,766 clocks on SSA**, above the 8,295-clock limit, against 7,788 on normal. An
edge-by-edge trace shows the Lisp runtime freeing a buddy allocation under `ProgramLock`.
Timer 0 became pending during coalescing and ran at unlock, extending the same masked interval.
The FIFO was empty. The loader overruns in the table are separate from this interval.

Main introduced `STACKROOM`, which reads DSP and RSP before pushing its result. Treating it
as an ordinary operation allowed inlining or moving a local onto the data stack to change the
result at its 2,048-byte boundary. The merged compiler uses its existing context-observer
restrictions for this instruction. A guest test sets each stack limit in turn and checks the
boundary on both backends. All 43,200 differential guest executions matched the host results
across six configurations, replaying seeds 823000–823399 and 824000–824399 and adding
826000–826399 for each of six generators.
Both clean backends passed the standard, slow and desktop suites. The compiler harness passed
all 712 checks on each backend with the exact stack-limit regression included.

## Verified allocator follow-up

On build 111, the longest SSA debug-frame REPL interval spent 7,783 clocks in the locked
free path. A pending Timer 0 interrupt then consumed another 1,983 clocks before the
guest resumed. Three root lookups during validation and coalescing spent 3,162 clocks in
`root_pages`. It repeatedly halved the maximum root size to find the largest power of two
that fit the remaining pages. Build 112 caps the count at the same maximum and finds its
highest set bit in a fixed number of shifts. The free-list and block checks still run
under the same lock.

| Longest masked REPL interval (clocks) | Normal | SSA | Normal with frames | SSA with frames |
| --- | ---: | ---: | ---: | ---: |
| Original allocator, original timer schedule | 6,703 | 6,543 | 7,788 | 9,766 |
| Bounded sizing, original timer schedule | 4,300 | 4,321 | 5,499 | 7,516 |
| Bounded sizing, timer forced pending during free | 5,971 | 5,906 | 7,517 | 7,516 |

On build 112, shifting Timer 0 to expire 65 or 3,121 clocks into the traced interval
gave the same maximum in each configuration. With expiry delayed past unlock, the framed
free took 5,499 clocks on normal and 5,524 on SSA. All 16 replays returned 300. The worst
measured interval during this REPL workload was 778 clocks below the 8,295-clock limit.
The same forced overlap reached 9,806 clocks on the original framed normal build.

| Window | Normal clocks | SSA clocks | Normal spills / fills | SSA spills / fills | Longest masked, normal / SSA |
| --- | ---: | ---: | ---: | ---: | ---: |
| Loader boot to first check | 12,987,839 | 12,571,626 | 13 / 0 | 10 / 0 | 3,183 / 3,053 |
| DUEL ELF parse | 5,956,939 | 5,853,799 | 0 / 0 | 0 / 0 | 1,647 / 1,564 |
| Lisp REPL form | 26,079,990 | 25,319,994 | 5,921 / 5,919 | 1,768 / 1,765 | 4,300 / 4,321 |
| Guest CC compiling hello.c | 68,417,466 | 67,767,814 | 589 / 588 | 406 / 406 | 63,007 / 63,214 |
| Boot from reset, 16M edges | 15,941,245 | 15,909,141 | 49 / 28 | 30 / 14 | 12,563 / 12,050 |
| Console from reset, 60M edges | 59,999,958 | 59,999,960 | 185 / 154 | 187 / 166 | 5,264 / 5,168 |
| Console, phase 1 through halt | 1,053,597,811 | 1,052,317,709 | 40,021 / 40,008 | 29,763 / 29,758 | 7,023 / 6,921 |

The four fixed jobs took 113,442,234 clocks on normal and 111,513,233 on SSA (1.70% fewer).
Compared with the merged tree before the allocator fix, they saved 284,984 and 207,840
clocks respectively. The complete console took the same clocks on both runs of each backend.
Its longest masked spans with debug frames were 8,037 on normal and 7,348 on SSA.
Near-expiry timer lateness was 12/13 on normal and 9/10 on SSA, or 81/80 and 87/86 with
debug frames. The boot and guest-compiler loader intervals still exceed 8,295 on both backends.

Within SSA, enabling immediate ADD saved 351,220 clocks across the four jobs and 15 REPL
spills. It added 44 guest-compiler spills and 395 full-console spills. The full console
took 1,046,077,871 clocks with the rewrite disabled and 1,052,317,709 with it enabled.
The selected SSA configuration includes the rewrite.

The sizing results matched the old algorithm for every count through 65,537, values adjacent
to each unsigned 32-bit power of two, the maximum unsigned value and 100,000 mixed inputs.
The allocator suite passed on all four configurations. An additional guest test filled four
roots of 8, 4, 2 and 1 pages, checked failed and successful resizing across roots, preserved
the allocation contents and returned all pages. All 43,200 differential guest results matched
their host oracles across six compiler configurations.
The merged normal and SSA builds each passed `make test` and `make test-all`, including
all 712 compiler checks and the slow and desktop suites.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
