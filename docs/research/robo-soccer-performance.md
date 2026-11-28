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

## Lisp follow-up

Benchmark the seed evaluator and a prebootstrapped native Lisp world separately.
Use the same seed and compare generation programs and scores. Time tree growth,
tournament selection, subtree grafting, and reporting with fitness lookups
already cached so the C matches are outside that interval. Then measure the
uncached run with the native fitness calls included. Report clocks per bred
candidate and native dispatches alongside wall time. Measure cold compiler
bootstrap and GC separately from steady training.

The original tree translation repeatedly called Lisp symbol lookup, sequence
access, and list recursion for small trees. The 24.5-second sample includes the
whole translation loop. Per-primitive counters or entry and return breakpoints
are needed to attribute that time to call dispatch, allocation, or value
operations. This profile does not quantify native Lisp compiler output or GC
cost.

## Follow-up experiments for the compiler and CPU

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

Moving tree translation across the application/guest-C boundary cut fitness
time in the original demo. The follow-up isolated repeated Lisp dispatch and
software division as further costs. Frame traffic and fixed-point collision
work are the next candidates for dynamic profiling.

## Reproduce

Build a fresh image and start the headless MCP server from the repository root.

```sh
make build/cons32-mcp
sh examples/lisp/robo-soccer/pack.sh build/robo-soccer-profile.img
build/cons32-mcp build/kernel.c32n --disk build/robo-soccer-profile.img
```

Through MCP, wait for the guest shell, then enter
`run robolisp --no-debugger --seed /SOCCER.LSP`. Queue a benchmark form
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

[Native ISA v5](../../spec/isa/native-v5.md) ·
[C calling convention](../../spec/abi/c-calling-v1.md) ·
[Sound ABI](../../spec/abi/libsnd-v1.md) ·
[Graphics ABI](../../spec/abi/libgfx-v1.md)
