<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Robo-Soccer performance profile

Robo-Soccer is a repeatable workload for the CONS-32 Lisp evaluator, C compiler,
native stack ISA, and devices. Lisp owns population construction, tournament
selection, subtree crossover and mutation, fitness caching, and reporting.
Guest C converts the generated trees and runs the match solver. The scene engine
draws the field and five sprites. The sound device loops the backing score.

## Measurement setup

The measurements use a 16 MiB CONS-32 guest with the v5.0 kernel and a 32 MiB
system disk. The host was an arm64 Mac. The repository base is `efdcddf`, with
the [Robo-Soccer example](../../examples/lisp/robo-soccer/README.md) built as an
opt-in program by the repository's `cons32cc`. The guest clock runs at a
nominal 16 MHz. Treat desktop wall-clock results as observations of this host.

The benchmark program is the generation 2 champion for demo seed 103 and
population eight.

```lisp
(NEAR-SIDEWALL KICK INTERCEPT)
```

Use the following forms at the `ROBOLISP` seed REPL after the prompt appears.

```lisp
(%soccer-eval '(near-sidewall kick intercept) 103 0)
(rs-evaluate '(near-sidewall kick intercept))
```

The first form evaluates two paired Chaser matches and returns
`#(2 0 0 2 2 0 2)`. The second evaluates six matches across three opponents
and returns `#(14 4)`, for 14 match points and a goal difference of +4.
Each match plays two 300-tick halves. The timed forms include dispatch around
the calls, tree translation, scoring, and printing the result.

## Guest timings

| Workload | Lisp tree encoding | Native tree encoding | Difference |
| --- | ---: | ---: | ---: |
| Chaser pair, 1,200 simulation ticks | 120 million clocks, 7.50 s | 33 million clocks, 2.06 s | 73% fewer guest clocks |
| Training fitness, 3,600 simulation ticks | 212 million clocks, 13.25 s | 123 million clocks, 7.69 s | 42% fewer guest clocks |

Results matched between both paths. The original driver translated each
three-node tree to a 31-slot vector through Lisp calls. Five translations in a
Lisp `DOTIMES` took 392 million guest clocks, about 24.5 seconds including the
loop and printing. The replacement reads the same tree directly in the native
evaluator. It bounds traversal to 31 nodes and validates the names and arity
before starting the match.

The native-encoding Chaser pair used 4.59 million native dispatches, or about
3,830 per simulation tick. The six-match workload used about 16.87 million
dispatches. These counts include kernel and REPL work within the measurement
window. The solver processes one simulated second in about 1.65 million guest
clocks on the Chaser fixture. The full generation takes longer because it tests
multiple candidates and does Lisp breeding and reporting between evaluations.

The original timings used 4-million-clock MCP slices. The replacement timings
used 1-million-clock slices. Each row reports the elapsed count at the first
observed completed prompt. The final slice can include idle clocks. The numbers
are workload comparisons, with the percentages rounded to whole points.

## First Lisp and C compiler changes

The follow-up started from the published demo at `dae32ad`. These runs use the same
v5.0 kernel and match inputs. Each column adds the change in its heading to
the preceding build. The probe warms its structural fitness cache before timing
two candidates from a fixed population with RNG seed 103.

| Workload | Published demo | Cache Lisp syntax | Lower constant division | Direct Lisp builtin calls |
| --- | ---: | ---: | ---: | ---: |
| Chaser pair | 33M | 32M | 26M | 26M |
| Six-match fitness | 123M | 114M | 88M | 87M |
| Two cached breeding candidates | 271M | 162M | 94M | 80M |

Values are guest clocks, sampled in one-million-clock slices. The match output
and both cached offspring were identical across all builds. The final changes
cut six-match fitness by 29% and the cached Lisp probe by 70%. The complete
six-match form took 5.44 simulated seconds. The two cached candidates took
5.00 simulated seconds, including REPL result printing. The full default
training run completed in 2.37 billion guest clocks and retained the three
generation scores, 6, 8, and 14, and their original winning trees.

- **Lisp evaluator.** An interned operator now carries its syntax classification,
  including the ordinary-call case. Each execution still checks the current
  compiler mode and current function or macro binding. A cached ordinary builtin
  can go straight to its handler. Calls that manage logical frames still use the
  separate control dispatcher. Bands continue to serialize the special-declaration
  flag, and the runtime repopulates both caches when it needs them.
- **C/HolyC32 code generation.** A literal power-of-two divisor now lowers to a
  shift. Signed division by a positive power of two adds the rounding bias only
  to negative dividends. Unsigned remainder by a power of two uses a mask.
  The collision search midpoint now uses the signed shift sequence. Tests
  cover negative inputs, the signed minimum, the largest unsigned power of two,
  and side effects for a divisor of one.
- **CPU attribution.** The Chaser pair dispatched about 4.74M native instructions
  after the changes, up from about 4.59M, while guest clocks fell by 21%.
  Prioritize microcycles spent per opcode over dispatch counts alone.
  The remaining frame loads and stores warrant a dynamic hot-path measurement
  before changing the C stack layout or microcode.

To repeat the cached breeding probe, add the fixture to the benchmark disk
before opening the guest. The fixture uses synthetic fitness and temporarily
redefines training fitness in the active Lisp session. Run it in a separate
session after recording the match timings.

```sh
build/cons32-disk build/robo-soccer-profile.img put     examples/lisp/robo-soccer/profile.lsp /PROBE.LSP
```

At the `ROBOLISP` seed REPL, evaluate the following forms in order. Time
the second form after the first has finished warming the cache.

```text
:load /PROBE.LSP
(rs-cache-probe)
```

The expected result is RNG state `1222958` and two mutations, `CHASE` and
`(BALL-NEAR (RACING-HOME GUARD GUARD) (BALL-UP WING-UP CHASE))`.

## Dynamic frame and literal profile

This pass starts from `3fb2d04`. A standalone v5.0 C probe runs the same
three opponent pairs with the same policy and seeds as the Lisp six-match
form. It calls `soccer_series` with seeds 103, 252, and 401 and a null service
callback. The probe returns its match points in the high half of the result
word and its goal difference in the low half. Both images halt with
`000E0004`, for 14 points and +4 goal difference.

An instrumented host monitor recorded each native dispatch PC and charged the
clocks up to the next dispatch to that instruction. The compiler's assembly
listing mapped PCs to functions. These counts include opcode fetch, execution,
and stack or bus waits. The halt interval and time before the first dispatch
are outside the per-opcode sums. The disposable instrumentation preserves the
emulated clock and the normal executable uses the stock monitor.

| Opcode | Baseline dispatches | Baseline clocks | Optimized dispatches | Optimized clocks |
| --- | ---: | ---: | ---: | ---: |
| `LDL` | 1,477,422 | 8,331,704 | 1,894,843 | 10,587,096 |
| `LIT` | 2,473,171 | 8,486,479 | 2,072,639 | 7,328,879 |
| `STL` | 1,356,057 | 9,518,325 | 1,301,105 | 9,122,203 |
| `STORE` | 406,082 | 1,622,754 | 404,998 | 1,618,418 |
| `LOAD` | 1,095,910 | 4,311,924 | 539,793 | 2,144,132 |
| `LEAL` | 614,301 | 2,030,766 | 196,548 | 634,432 |
| `PICK` | 295,249 | 3,658,292 | 181,897 | 2,270,602 |

The largest baseline clusters of these instructions were the collision search
in `contact_range`, the point construction and return in `soccer_delta`, and
the repeated bounds work in `contain_robot`. Four compiler changes followed.

1. Direct word-sized members of frame objects use `LDL` and `STL`.
   Address-of folds the field offset into `LEAL`. The compiler also reads small,
   aligned, nonvolatile local records directly when passing or copying them.
2. A complete automatic initializer can skip preliminary zero stores when
   explicit word stores cover the entire object and each value reads only
   constants or distinct automatic storage. Partial, padded, volatile, and
   potentially aliasing initializers use the general path.
3. An ordinary local in `x < 0 ? -x : x` is loaded once and reused on both
   arms. This removes about 81,000 reloads from the solver's absolute-value
   helper.
4. Signed division by two uses one logical sign-bit shift to produce the
   rounding bias. The collision midpoint uses this sequence, saving about
   109,000 literal and mask dispatches across its iterations.

The new compiler produces more `LDL` dispatches because it replaces general
address and load sequences with frame reads. Across the seven opcodes in the
table, clocks fall from 37.96M to 33.71M. The complete solver falls from
**77,124,574 to 71,398,008 guest clocks**, about **7.4%**, and native
dispatches fall from 13.80M to 12.19M. The remaining `DIV` instructions
still account for 16.39M clocks. Frame-store traffic in collision search and
address work in pitch bounds are candidates for a later pass.

With the same kernel and the game rebuilt by the new compiler, the timed
Lisp Chaser form fell from 26M to 24M clocks. The six-match form fell from
87M to 81M clocks and still returned `#(14 4)`. These REPL measurements
use one-million-clock slices as above. The full seed-103 run also reproduced the
same winning trees and scores of 6, 8, and 14 in 2.25 billion guest clocks.

## What the compiler emitted

These are baseline static instruction sites from a joined v5.0 C assembly listing.
Dynamic frequency depends on the selected policy, the encounter, and whether
robots collide.

| Function | Instructions | `LDL` | `LIT` | `STL` | `CALL` | `DIV` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `soccer_physics` | 270 | 36 | 61 | 10 | 9 | 2 |
| `soccer_tick` | 258 | 31 | 67 | 6 | 7 | 0 |
| `soccer_target` | 366 | 21 | 80 | 27 | 3 | 0 |
| `contact_range` | 54 | 11 | 4 | 9 | 1 | 1 |
| `touch_ball` | 215 | 20 | 45 | 13 | 6 | 3 |
| `scale` | 43 | 5 | 5 | 9 | 0 | 2 |

In `soccer_physics`, frame loads, literal loads, and frame stores account for
107 of 270 sites. Another 25 `LOAD` and 12 `STORE` sites move values through
addresses. Even `soccer_abs` emits a frame, spills its argument, and reloads
it on both return paths. The contact search emits `LIT 2` and `DIV` in its
binary-search loop for `(low + high) / 2`. Both inputs there are nonnegative.

## Graphics and sound

The pitch scene published five sprites in a fully visible frame. The device
reported 7,376 render edges, about 0.46 ms of guest time. Large GUI clears were
moved to the buffered raster so LIBGFX can issue a Blitter fill. The score and
program panels mirror incremental updates onto both raster pages. The C solver
still advances at 60 simulation ticks per second in a live duel.

The initial music player called the synth from the training and rendering
service path. Guest work could delay a note change. The shipped backing track
uses the sound device's looping sample channel. Referee cues use a hardware
synth voice. During program inspection a 96-million-clock capture produced
264,600 stereo frames, of which 261,060 were non-silent, across the backing
track's approximately 4.93-second loop. The same path generates music while
training and while inspecting or pausing a duel. The wave itself has silence
at some sample positions.

In one live training sample the desktop advanced 46.13 million guest clocks
over 3.006 host seconds, or about 15.34 MHz. Guest PCM verification measures
the device stream. SDL playback also depends on the desktop pacing and the
host's 50 ms audio preroll. Measure host queue underruns separately when
investigating audible stalls.

Live MCP used to read the instruction dispatch counter on each guest clock,
including runs with no breakpoints. Those runs now advance without watching
dispatch edges. The word-encoded desktop build from `b6a778e`, compiled with
Odin's speed optimizations, averaged 15.99 MHz over a 24-second snapshot
interval during native training.
Frame-boundary samples showed about 14 ms per 266,667 clocks of CPU and device
work and about 0.6 ms for SDL presentation. Over 2,160 frames the fixed-rate SDL
queue, tested with the dummy audio driver, never emptied after preroll. The
guest sound clock and the host playback rate were unchanged. With real
audio and parallel test emulators running on the same M5 Max, the desktop
dropped to 12.88 MHz. Pausing the test jobs brought the same training session
back to 16.00 MHz over ten seconds. Keep test emulators off the critical path
when measuring real-time playback.

## Native Lisp compiler

The native Lisp compiler compiled eleven unmodified definitions from the trainer
and its shared GP tree code. The module included `rs-breed`, `rs-tournament`,
`rs-better`, and the subtree traversal and grafting functions. The emulator
trace counted dispatches by opcode and charged clocks from each dispatch to the
next. The installed C32M code address range isolates the generated Lisp code.
The whole-probe clock count also includes runtime bridges, Lisp dispatch and
REPL work. Both builds used the same kernel, ISA, C compiler and fixture input.
The baseline compiler and runtime came from `3fb2d04`.

The fixture breeds twice from the published eight-member population at RNG
seed 103 with synthetic fitness and an initially empty structural fitness cache.
The compiler seed runs in the interpreter while producing the C32M module.
The eleven compiled definitions execute natively in the timed probe. The driver
and the remaining definitions use the seed evaluator. Match simulation,
graphics, and music are outside the measurement.

The old compiler saved world, process and frame into a C frame in every
continuation. A lexical copy reloaded the frame and world for each of three
bridge calls. The new compiler emits stack arguments followed by a direct `JMP`
for continuation, return, stage-call, constant-store and lexical-copy entries.
The store and copy bridges write the destination and set the continuation in
one call from generated code. Capture-cell dereferencing, GC write barriers,
multiple values and logical safe points still use the existing runtime.

The eleven-function module contains 449 continuations in both builds. Its native
code shrank from 56,464 to 24,128 bytes, a reduction of 57%.

The timing run installed the compiled modules into fresh trainer sessions
before taking the measurements. Both runs produced the same two mutations
and RNG state `1222958`.

| Opcode | Dispatches before | Dispatches after | Guest clocks before | Guest clocks after |
| --- | ---: | ---: | ---: | ---: |
| `LDL` | 7,167 | 1,752 | 39,394 | 9,748 |
| `LIT` | 9,047 | 6,534 | 36,188 | 25,103 |
| `STL` | 5,412 | 1,146 | 32,482 | 6,876 |
| `CALLI` | 3,389 | 876 | 23,723 | 6,132 |
| All emitted instructions | 30,585 | 15,100 | 188,259 | 72,524 |

The clocks charged to generated code fell 61%. `LIT` became the largest
remaining emitted-instruction cost. Measuring each of the 1,804 entry calls
through its return to the dispatcher includes bridge work. That interval fell
from 2,977,054 to 2,898,224 clocks, a 2.6% reduction. It covers about 7.7% of
the original probe. Named-call resolution and argument list construction can
run after the entry has returned to the dispatcher.

The whole probe took about 39 million clocks in both runs. Its measured
difference, 38.9M to 38.8M, is one MCP sampling interval. The end-to-end gain
is unresolved at that resolution.

A focused run compiled the production `rs-better` comparator and called it
four times with members of the same population. The pairs exercised wins,
losses and a tie. Both builds returned `(T NIL NIL T)`.

| Opcode | Dispatches before | Dispatches after | Guest clocks before | Guest clocks after |
| --- | ---: | ---: | ---: | ---: |
| `LDL` | 519 | 52 | 2,852 | 286 |
| `LIT` | 680 | 463 | 2,720 | 1,767 |
| `STL` | 393 | 39 | 2,358 | 234 |
| `CALLI` | 243 | 26 | 1,701 | 182 |
| All emitted instructions | 2,248 | 927 | 13,762 | 3,957 |

On the baseline, `LDL`, `LIT`, and `STL` together accounted for 58% of the
clocks charged to emitted code in this comparator. The direct transfers cut
that instruction group's clock cost by 71%. Logical slot access and Lisp calls
still run through the guest runtime. The emitted-code figures cover the native
instruction interval inside the module and exclude the bridge bodies.

### Native call follow-up

An address trace over the two-breed probe recorded 389 staged calls. Exclusive
costs included 215,596 clocks for argument staging, 144,255 for `apply_function`,
and 117,158 for list length checks across the probe. `wake_waiters` alone used
3.81 million clocks. The collector and tagged-object validation also appear
among the largest individual costs.

The dispatcher can now enter a fixed-arity native callee from the caller's
argument slots. It reads the current function binding, checks the descriptor
and argument count, and copies tagged arguments into the callee's GC roots.
This removes both the temporary list and the apply frame for matching native
calls. Methods, primitives, interpreted closures and extended lambda lists use
the normal apply path. The original compiled module entered 86 calls through
the shortcut. The fast path also skips closure validation for an unbound
function cell and reuses the checked closure when setting up native captures.

The compiler also folds a statically named target's setup into the call's
staging continuation. The target symbol travels as a module literal, and the
dispatcher resolves its binding after argument evaluation.

| Two-breed probe | Previous native build | Direct fixed-arity calls | Fused named calls added |
| --- | ---: | ---: | ---: |
| Whole-probe guest clocks | 38.8M | 36.2M | 33.1M |
| Whole-probe native dispatches | 8,621,139 | 8,039,894 | 7,332,201 |
| Compiled continuation entries executed | 1,804 | 1,804 | 1,415 |
| Compiled `LIT` dispatches | 6,534 | 6,534 | 5,756 |
| Native size of the eleven-function module | 24,128 bytes | 24,128 bytes | 20,512 bytes |

The fused compiler removes 113 static continuations, including one setup entry
per named call site. The workloads produce identical offspring and RNG state.
The full probe saves about 15% over the previous native build. The C32M module
was compiled by each Lisp compiler in the guest and loaded before timing.

A headless `(rs-demo 103 8 2)` used real match fitness with the same eleven
compiled trainer functions. It fell from 1.955B to 1.901B guest clocks, a
2.8% reduction. Both runs produced scores of 6, 8, and 14 and identical
champions for every generation. The final program was
`(NEAR-SIDEWALL KICK INTERCEPT)`.

### Adjacent argument fusion

Call lowering prepares adjacent literals or lexical reads in pairs. The pair
entry writes the same consecutive argument slots in left-to-right order. It
uses the existing capture-cell read and write barrier for each argument.
Calls, macro forms and dynamic or global lookups keep their own entries.

The comparison loads the old and newly compiled trainer modules into separate
sessions with the same guest runtime. Compilation and module loading are outside
the measured intervals.

| Two-breed probe | Separate argument entries | Fused pairs |
| --- | ---: | ---: |
| Whole-probe guest clocks | 33.0M | 32.5M |
| Whole-probe native dispatches | 7,309,034 | 7,195,828 |
| Compiled continuation entries executed | 1,415 | 1,342 |
| Compiled `LIT` dispatches | 5,756 | 5,683 |
| Collector slice calls | 1,882 | 1,819 |
| Collector trace steps | 2,839 | 2,745 |
| Static continuation count | 336 | 299 |
| Native module size | 20,512 bytes | 19,624 bytes |

The runtime prepared 73 pairs and produced the same mutations and RNG state.
The probe used 1.5% fewer guest clocks. Timing from continuation entry through
the return from its bridge rose from 2.903M to 2.915M clocks in aggregate.
The savings came from the dispatch and collector work between continuations.

Full headless training with real match fitness used 1.901B guest clocks with
separate argument entries and 1.894B with fused pairs. The 7M-clock reduction
is about 0.4%. Seed 103 produced the same scores, 6, 8, and 14, and the same
champions in all three generations.

### Read-only slot microcode experiment

A scratch v5 microcode image read an already validated slot in five microwords.
The instruction takes the frame pointer from the stack and two immediate byte
offsets, one for the slots pointer in the frame and one for the chosen slot.
It follows both pointers and replaces the stack word with the tagged value.
This form uses the existing data stack to pass the frame pointer.

| Raw slot read loop | Guest clocks | Native dispatches | Final value |
| --- | ---: | ---: | ---: |
| Existing `LIT`, `ADD`, and `LOAD` instructions | 176,192 | 53,257 | Tagged 42 |
| Experimental fused slot read | 135,224 | 32,772 | Tagged 42 |

Both loops read 4,097 times, including the final read checked on the stack.
The difference is about 10 clocks per read. In the two-breed trainer, checked
raw and lexical read helpers accounted for about 93,000 exclusive clocks
across 537 and 242 entries respectively. That identifies the scale of the
current helper cost. A compiler integration would need proof of slot bounds
and whether a lexical can hold a captured cell before substituting the raw
instruction. The experimental opcode lives in the scratch v5 image.

A second experiment substituted the instruction into 23 compiled Robo-Soccer
branch sites. They use compiler-managed condition slots. The probe executed 79
of the raw reads and produced the same offspring. Clocks within the continuation
entries fell by 6,130, about 78 clocks per executed read. The whole probe still
rounded to 36.4M clocks. That comparison uses the same runtime and scratch
microcode image with the original and modified workload modules.

### CADR-style experiments

1. **Measure the remaining scheduler and collector costs.** Compare dispatch
   with and without runnable peers and measure the wake-time checks by process
   state. Count collection work alongside allocations and logical frame steps
   so changes to code generation can be compared at the same safe points.
2. **Track which slots can hold capture cells.** This would extend raw reads
   beyond compiler-managed condition slots. Slot writes also preserve GC
   shading and multiple-value metadata. A dedicated frame register would need
   defined behavior across interrupts and both Lisp and kernel task switches.
3. **Select primitives from call-site frequency.** Trace `CAR`, `CDR`, fixnum
   arithmetic and closure calls. Prototype a narrowly typed fast path first.
   Tag and overflow failures must still reach the Lisp condition machinery.
4. **Measure instruction fetch for a compact encoding.** Use the generated code
   size, executed operand mix and fetch stall counters to estimate the benefit
   of 16-bit encodings. Evaluate density on the same revision as the bridge
   changes so removed instructions are counted only once.

## Further C compiler and CPU experiments

1. **Measure dynamic opcode traffic first.** Count native dispatches and elapsed
   microcycles by opcode and by function for the Chaser pair and six-match
   fixture. Separate Lisp, solver, device service, and idle execution. Include a
   contact-heavy fixture so the division loop is exercised reproducibly.
2. **Keep short-lived values on the data stack.** Try avoiding frame spills
   for small leaf functions, retaining values across branches, and folding
   adjacent local stores and reloads when the slot has no observable alias.
   Compare dynamic `LDL`, `LIT`, `STL`, and generic memory traffic, then the
   elapsed guest clocks for both fixtures. Keep ABI and exception coverage.
3. **Strength-reduce proven divisions and inspect small aggregates.** Test the
   nonnegative midpoint first, where a shift preserves the signed result.
   Then inspect the instructions for the two-word point temporaries passed
   through `soccer_delta`, `drive`, and `scale`. Compare a compiler variant
   against equivalent C source with explicit scalar state before proposing an
   ABI change.
4. **Test microcode only after attribution.** Use the opcode measurements to
   select any load/store or dispatch fusion experiment. Compare clocks per
   native dispatch against the unmodified core. Keep the exact scoring and
   referee event sequence, and run the native, interrupt, and profile suites
   for any changed instruction path.

## Packed v6 with the main compiler changes

The joined build combines GitHub `main` at `9dd9de6` with packed v6 at
`342a575`. The main build uses simulator ABI 13 and the word-encoded ISA for
Robo-Soccer. Both packed builds use ABI 14 and ISA v6. Each build used the same
champion, match seeds, and evaluation forms.

| Workload | Main guest clocks | Prior packed guest clocks | Joined guest clocks | Reduction from prior packed |
| --- | ---: | ---: | ---: | ---: |
| Standalone C solver, six matches | 71,398,148 | 54,716,732 | 50,613,792 | 7.50% |
| Lisp Chaser pair | 23,357,228 | 17,537,801 | 16,439,682 | 6.26% |
| Six-match fitness, headless | 80,416,250 | 60,606,764 | 56,939,263 | 6.05% |
| Six-match fitness with graphics and music | 86,658,794 | 64,452,472 | 60,547,812 | 6.06% |
| Interpreted two-breed probe | 74,051,619 | 46,179,894 | 46,214,342 | −0.07% |
| Direct guest-compiled comparator | 510,586 | 400,276 | 374,828 | 6.36% |

All three builds reproduced the match results, the breeding RNG state and
mutations, and the comparator's `T` result. The joined audiovisual run
published 24 scenes and produced 4,382 non-silent frames in a separate
4,410-frame audio sample. The standalone solver image went from 13,648 bytes
on prior packed v6 to 12,908 bytes on the join. Its dispatch count went from
14,010,500 to 12,412,275. More frame accesses used `LDL`, while generic
`LOAD` fell from 1,095,910 to 539,793 dispatches and `LEAL` from 614,307 to
196,554. `DIV` still used 9,201,184 clocks on both packed builds.

The Lisp clocks start when the form is submitted at a warm prompt and end at
the first dispatch of the result printer. The compiled row calls the production
`rs-better` function on two fixed candidate vectors and verifies that it enters
the native dispatcher. Compilation is outside the timed window. The prior
full trainer compilation reached a 2-billion-clock cap on both reference
builds. The direct comparator is the native Lisp measurement here.

### Reproduce the packed comparator measurement

Build the demo disk with its normal pack script. Extract the comparator and the
installed ELF so the same code supplies both the workload and the symbol addresses.

```sh
make build/cons32-mcp build/ld-symbols
sh examples/lisp/robo-soccer/pack.sh build/robo-soccer-profile-v6.img
awk '/^\(defun / { emit = ($2 == "rs-better") } /^$/ { emit = 0 } emit' \
    examples/lisp/robo-soccer/training.lsp > build/COMPARE.LSP
build/cons32-disk build/robo-soccer-profile-v6.img put build/COMPARE.LSP /COMPARE.LSP
build/cons32-disk build/robo-soccer-profile-v6.img get /BIN/ROBOLISP build/ROBOLISP.elf
build/ld-symbols build/ROBOLISP.elf
build/cons32-mcp build/kernel.c32n --disk build/robo-soccer-profile-v6.img
```

Send each line through the guest console and wait for the prompt before
sending the next.

```text
run robolisp --no-debugger /DEMO/LISP/ROBO.LSP
(rs-better #(0 14 4 3) #(0 8 -2 7))
:load /LISP/CONTROL.LSP
:load /LISP/COMPILER.LSP
:compile /COMPARE.LSP
(rs-better #(0 14 4 3) #(0 8 -2 7))
```

For the timed form, use `task_list` to get the loaded ROBOLISP entry. Add the ELF
offset of `lisp_print` minus the offset of `__cc_entry`, and set a breakpoint
at that address. Queue the form without its newline, record `cpu_inspect` clocks,
then submit the newline and advance to the breakpoint. Set and clear another
breakpoint at the similarly resolved `lisp_native_step` entry to witness native
dispatch without advancing additional guest clocks. Clear the result breakpoint
and verify the printed `T`. Use `--isa=6` when explicitly building any flat v6
solver or assembly listing.

## Reproduce the earlier word-encoded measurements

Build a fresh image and start the headless MCP server from the repository root.

```sh
make build/cons32-mcp
sh examples/lisp/robo-soccer/pack.sh build/robo-soccer-profile.img
build/cons32-mcp build/kernel.c32n --disk build/robo-soccer-profile.img
```

Through MCP, wait for the guest shell, then enter
`run robolisp --no-debugger --seed /DEMO/LISP/ROBO.LSP`. Queue a benchmark form
and its newline with `console_type`. Read `cpu_inspect` before advancing
the queued newline. Advance with `run_until` in 1-million-clock slices
and use `console_read` to find the next complete `LISP>` prompt. Subtract
the initial `clocks` and `native.dispatches` from the final counters.
For a closer interval, reduce the slice size or use an entry and return
breakpoint. Use `make test-robo-soccer` to check deterministic referee
and replay fixtures before and after changes.

Generate the static instruction listing with all three translation units.

```sh
demo=examples/lisp/robo-soccer
build/cons32cc --compile-all --isa=5 -S -o build/robo-soccer-profile.s32 \
    "$demo/physics.c" "$demo/referee.c" "$demo/policy.c"
```

For the earlier native Lisp compiler run, build a fresh word-encoded demo image
at the revision for that measurement. Stage the seed sources as a single file
to fit the guest shell's input limit. Extract the eleven hot definitions from
the same game sources that the image uses.

```sh
demo=examples/lisp/robo-soccer
seed=system/lisp/compiler
{
    cat "$demo/../maze-gp.lsp" "$demo/training.lsp"
    sed '$d' "$demo/profile.lsp"
    cat "$seed/CONTROL.LSP" "$seed/COMPILER.LSP"
} > build/robo-boot.lsp
awk '/^\(defun / {
    hot = $2 ~ /^(mz-(random|nodes|depth|subtree|graft)|rs-(random|grow|candidate|better|tournament|breed))$/
} /^$/ { hot = 0 } hot' "$demo/../maze-gp.lsp" "$demo/training.lsp" > build/robo-hot.lsp
build/cons32-disk build/robo-soccer-profile.img put build/robo-boot.lsp /BOOT.LSP
build/cons32-disk build/robo-soccer-profile.img put build/robo-hot.lsp /HOT.LSP
```

Enter these commands, waiting for the Lisp prompt after each.

```text
run robolisp --no-debugger /BOOT.LSP
:compile /HOT.LSP
(rs-cache-probe)
```

Time only the last command, using 100,000-clock MCP slices. For the opcode
counts, record address, opcode and clocks between native dispatches at
`hardware/cpu/fetch.c` in a profiling build. Log the code address and word count
from `module_code_load` when `/HOT.LSP` installs. Keep only dispatch addresses
within that range when tabulating emitted code. To include bridge clocks,
start at the first dispatch in the module and end when the original native
return address has popped on the same return stack.

[Native ISA v5](../../spec/isa/native-v5.md) ·
[C calling convention](../../spec/abi/c-calling-v1.md) ·
[Sound ABI](../../spec/abi/libsnd-v1.md) ·
[Graphics ABI](../../spec/abi/libgfx-v1.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
