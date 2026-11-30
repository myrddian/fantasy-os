# Performance log

The owner asked on 2026-11-29 for benches to be run after each task while the block operations, glyph plane, Blitter v2 and Plan G1 are built. They are measurements, not tests: each was run on its own on the M1 Max reference host, with no other build or test running. Guest numbers are clock edges at 16 MHz, where a frame is 266,666 edges.

## 2026-11-29: block operations, after Task 4 (branch block-ops, 2dafb89)

**Line operations.** These are edges for each further unit inside a 32-unit chunk.

| Operation | Target | Before (Task 1) | Now | ADR target |
| --- | --- | ---: | ---: | ---: |
| MOVEW | RAM to RAM | 26 | 8 | ≤ 9 |
| MOVEW | draw page | 26 | 10 | ≤ 10 |
| FILLW | RAM | 21 | 5 | ≤ 5 |
| MOVEW, 1 unit | RAM | 118 | 46 | ≤ 70 |

**Rectangle operations.**

| Case | Edges | Edges per byte | Note |
| --- | ---: | ---: | --- |
| MOVER 320 × 240, RAM to draw page | 196,525 | 2.56 | Target ≤ 200,000. About 0.74 frame |
| MOVER 320 × 240, RAM to RAM | 177,311 | 2.31 | |
| FILLR 320 × 240, draw page | 137,110 | 1.79 | |
| MOVEK 320 × 240, draw page | 812,727 | 10.58 | Keyed, byte by byte, 10 per further byte |
| Longest span without an interrupt point | 820 | | Limit ≤ 937 |

**Lisp primitives.**

| Primitive | Edges per unit |
| --- | ---: |
| `copy-byte-vector-range` | 9.96, using MOVEB; the word path would be about 3, a follow-up |
| `fill-byte-vector-range` | 6.12 |
| `copy-byte-rect`, 64 × 48 | 2.95 |
| `copy-byte-rect-key` | 10.23 |
| `fill-byte-rect`, 64 × 48 | 1.93 |
| `copy-vector-range`, per element of a general vector | 224 |

**Console** (`make bench-console`). Unchanged from PR #30. The kernel still links the scalar `string.c`, and giving it the block path is a follow-up.

| Operation | Clocks |
| --- | ---: |
| `cons32_putc`, no scroll | 647 |
| Scroll, a newline at the bottom | 64,305 |
| `Print` of a line that scrolls | 85,274 |
| `ConClear` | 66,452 |
| Longest interrupts-off span | 8,295 |

**Emulator** (`make test-emulator-performance`). Baseline from Task 1: duel 38.85 and panel 39.92.

| Workload | Guest MHz | p99 frame work |
| --- | ---: | ---: |
| Robo-Soccer duel | 39.30 | 7.07 ms |
| 1024 × 768 panel | 40.12 | 6.86 ms |

## 2026-11-29: block operations, final fix wave (branch block-ops)

**Rectangle entry.** MOVER and MOVEK now also refuse a source that meets the descriptor (ruling R12). That adds 2 edges to every full entry of those two operations, and nothing to a continuation or to FILLR. The bench now also prints each whole rectangle's first chunk.

| Case | Edges | First chunk | Longest span |
| --- | ---: | ---: | ---: |
| MOVER 320 × 240, RAM to draw page | 196,527 | 190 | 334 |
| MOVEK 64 × 8 =, strides `0x10000` | 6,407 | 614 | 750 |
| MOVEK 8 × 200, draw page to draw page | 20,603 | 325 | 820 |

The longest measured first chunk is 614 edges, and the longest measured span is still 820, under the limit of 937. MOVER of one unit in RAM went from 90 to 92 edges.

**Lisp primitives.** The byte-vector copy and fill now call the profiled libc `memmove` and `memset`, so aligned ranges take MOVEW and FILLW.

| Primitive | Before | Now (edges per unit) |
| --- | ---: | ---: |
| `copy-byte-vector-range` | 9.96 | 3.09 |
| `fill-byte-vector-range` | 6.12 | 1.56 |

## 2026-11-29: glyph plane, after Task 1 (branch glyph-plane)

The glyph plane's memories, registers and composition (ADR 0030 §1–§3). The benches draw no glyphs, so the plane stays disabled and composition skips it. Each bench was run twice on its own. The "before" column was measured on this branch at 0449d36, just before the change.

**Emulator** (`make test-emulator-performance`). Last entry: duel 39.30 and panel 40.12.

| Workload | Before | Run 1 | Run 2 | p99 frame work, run 2 |
| --- | ---: | ---: | ---: | ---: |
| Robo-Soccer duel | 39.50 MHz | 38.89 MHz | 39.22 MHz | 7.12 ms |
| 1024 × 768 panel | 40.44 MHz | 39.96 MHz | 40.33 MHz | 6.82 ms |

**Video** (`make bench-video`), host nanoseconds.

| Case | Before | Run 1 | Run 2 |
| --- | ---: | ---: | ---: |
| `compose_ns` | 716,791 | 745,187 | 741,083 |
| `copper_compose_ns` | 742,271 | 771,000 | 770,813 |
| `render_ns`, code not changed | 2,915,833 | 3,026,000 | 3,014,624 |

Compose rose by about 3–4 %, but render, whose code this task did not touch, rose by as much, so most of that is host variance. Guest MHz stays inside the spread of the earlier entries.

## 2026-11-29: glyph plane, after Task 2 (branch glyph-plane)

The Blitter completion interrupt (source 7) and Blitter operand locks that wait instead of refusing (ADR 0030 §6). The lock comparison is the same one as before, now answering not ready, and retirement sets one more PENDING bit, so no change is expected. Each bench was run once on its own.

**Emulator** (`make test-emulator-performance`). Last entry: duel 39.22 and panel 40.33.

| Workload | Now | p99 frame work |
| --- | ---: | ---: |
| Robo-Soccer duel | 39.34 MHz | 7.16 ms |
| 1024 × 768 panel | 40.21 MHz | 6.85 ms |

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 740,687, `copper_compose_ns` 769,000, `render_ns` 3,016,291, `blit_ns` 212,667 for 1,579,040 edges. All are within the spread of the Task 1 runs.

## 2026-11-29: glyph plane, after Task 4 (branch glyph-plane)

The software side of ADR 0030: LIBGFX glyph calls, LIBGFX blits and fills banded to at most 32,768 edges that sleep in the kernel's new `BlitWait`, the kernel's source 7 handler and MCP `glyph_read`. The emulator and video code did not change, so no change is expected. Each bench was run once on its own.

**Emulator** (`make test-emulator-performance`). Last entry: duel 39.34 and panel 40.21.

| Workload | Now | p99 frame work |
| --- | ---: | ---: |
| Robo-Soccer duel | 39.43 MHz | 7.54 ms |
| 1024 × 768 panel | 40.22 MHz | 6.88 ms |

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 736,312, `copper_compose_ns` 760,416, `render_ns` 2,997,353, `blit_ns` 210,666 for 1,579,040 edges. All are within the spread of the Task 1 and Task 2 runs. The video bench drives the Blitter through raw registers, so banding does not apply to it.

## 2026-11-29: glyph plane enabled, final review (branch glyph-plane)

`make bench-video` gained a case that composes 1024 × 768 frames with the glyph plane off and then on, 128 × 48 opaque cells at 8 × 16, over the same scene. It reports host time only. Each run was the whole bench on its own, median of 60 frames.

| Run | `glyph_off_compose_ns` | `glyph_on_compose_ns` |
| ---: | ---: | ---: |
| 1 | 715,958 | 1,227,646 |
| 2 | 712,437 | 1,212,770 |
| 3 | 708,625 | 1,226,354 |

The enabled plane adds about 0.5 ms (0.51 to 0.52 ms) to each composed frame on this host, roughly 1.7 times the plane-off time with the scene included. The final review's standalone measurement, without the scene, was 0.82 ms on against 0.30–0.44 ms off.

## 2026-11-29: Blitter v2, after Task 1 (branch blitter-v2)

The register page and the destination logic stage (ADR 0031 §1–2). Each write now passes a 2-bit function in the blit's transfer loop, and a mode other than replace takes a separate row loop, so replace mode runs the v5 path. No change is expected. Each bench was run on its own.

**Emulator** (`make test-emulator-performance`). Last entry: duel 39.43 and panel 40.22. The first run gave a duel of 36.37 MHz and a panel of 40.02, which is host variance; a rerun gave the figures below.

| Workload | Now | p99 frame work |
| --- | ---: | ---: |
| Robo-Soccer duel | 39.42 MHz | 7.38 ms |
| 1024 × 768 panel | 40.10 MHz | 7.01 ms |

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 747,333, `copper_compose_ns` 775,208, `render_ns` 3,024,291, `blit_ns` 214,125 for 1,579,040 edges, `glyph_off_compose_ns` 751,208 and `glyph_on_compose_ns` 1,352,312. All are within the spread of the earlier entries. The bench's blit is a replace-mode fill, so it does not exercise the logic modes yet.

## 2026-11-29: Blitter v2, after Task 2 (branch blitter-v2)

The expand operation (START 4, ADR 0031 §2). It adds a bit-select row loop in its own file and a case in the transfer loop. Copy, fill and key copy in replace mode keep their v5 path, so no change is expected. Each bench was run on its own.

**Emulator** (`make test-emulator-performance`), one run: duel 39.43 MHz with p99 frame work 7.25 ms, panel 40.10 MHz with 6.91 ms. Both equal the Task 1 entry.

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 745,417, `copper_compose_ns` 771,187, `render_ns` 3,024,896, `blit_ns` 214,875 for 1,579,040 edges, `glyph_off_compose_ns` 745,125 and `glyph_on_compose_ns` 1,361,854. All are within the spread of the Task 1 entry. The bench's blit is a replace-mode key copy, so it does not exercise expand. A full-page expand case is left to Task 6, which owns the bench cases.

## 2026-11-29: Blitter v2, after Task 3 (branch blitter-v2)

The line operation (START 5, ADR 0031 §2). It adds a Bresenham stepper in its own file and a branch at admission and in the cost. Copy, fill, key copy and expand keep their paths, so no change is expected. Each bench was run on its own.

**Emulator** (`make test-emulator-performance`), one run: duel 39.80 MHz with p99 frame work 7.10 ms, panel 40.32 MHz with 7.11 ms. Both are within the spread of the Task 2 entry.

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 747,875, `copper_compose_ns` 765,208, `render_ns` 3,024,312, `blit_ns` 214,083 for 1,579,040 edges, `glyph_off_compose_ns` 749,437 and `glyph_on_compose_ns` 1,282,750. All are within the spread of the earlier entries. The bench has no line case yet. The 1,000-line case is left to Task 6, which owns the bench cases.

After the Task 3 fix round (rulings B-R8 and B-R9: every Bresenham step walked, and raw line destinations), each bench was run on its own. **Emulator:** duel 39.63 MHz with p99 7.30 ms, panel 40.63 MHz with 6.78 ms. **Video:** `compose_ns` 770,083, `copper_compose_ns` 775,395, `render_ns` 3,109,354, `blit_ns` 215,250 for 1,579,040 edges, `glyph_off_compose_ns` 736,270 and `glyph_on_compose_ns` 1,276,291. All are within host spread. The bench still has no line case.

## 2026-11-29: Blitter v2, after Task 4 (branch blitter-v2)

The descriptor queue and its vertical-blank start (ADR 0031 §3). Each video tick now makes one status-word test before the Blitter countdown, and the vertical blank one more. Single STARTs keep their path, so no change is expected. Each bench was run on its own.

**Emulator** (`make test-emulator-performance`). The first run gave a duel of 37.84 MHz (p99 7.54 ms) and a panel of 38.96 MHz (7.17 ms). A rerun gave a duel of 39.05 MHz with p99 frame work 7.29 ms and a panel of 39.54 MHz with 7.27 ms. Both runs are within host spread of the Task 3 entries (39.4–39.8 and 40.1–40.6), at the low end.

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 762,812, `copper_compose_ns` 778,187, `render_ns` 3,075,458, `blit_ns` 215,417 for 1,579,040 edges, `glyph_off_compose_ns` 752,583 and `glyph_on_compose_ns` 1,281,917. All are within the spread of the earlier entries. The bench has no queue case yet. The 200-icon queue case is left to Task 6, which owns the bench cases.

After the Task 4 fix round (ruling B-R2': the descriptor is fetched half by half over 48 edges, and the machine's quiet-edge window now stops at every fetch edge of a running queue), each bench was run on its own. **Video:** `compose_ns` 775,479, `copper_compose_ns` 785,645, `render_ns` 3,121,124, `blit_ns` 217,854 for 1,579,040 edges, `glyph_off_compose_ns` 759,313 and `glyph_on_compose_ns` 1,306,104. **Emulator:** the duel ran at 36.3–37.2 MHz (p99 7.57–8.51 ms) and the panel at 37.2–38.4 MHz (7.32–7.43 ms) over four runs. The host was slower during this session. The previous commit, 378142a, measured back to back gave a duel of 37.22 MHz and a panel of 38.16 MHz, the same within spread, so the change costs nothing measurable when no queue runs.

## 2026-11-29: Blitter v2, after Task 5 (branch blitter-v2)

Raster regions and the display Copper targets for the glyph plane and the regions (ADR 0031 §4). Each composed row now makes two flag tests for Copper moves and one call that returns the framebuffer row unchanged while every enabled region shows its pixels in place, as region 0 does at reset. A remapped row is built with two copies per covering region. Each run was on its own, with the 362258e binaries ("before") and this commit's ("after") run back to back, alternating.

**Emulator** (`make test-emulator-performance`):

| Run | Duel | Panel |
| --- | ---: | ---: |
| Before 1 | 36.85 MHz (p99 8.26 ms) | 38.56 MHz (8.24 ms) |
| After 1 | 37.70 MHz (7.55 ms) | 39.51 MHz (7.06 ms) |
| Before 2 | 38.58 MHz (7.51 ms) | 39.42 MHz (7.06 ms) |
| After 2 | 39.32 MHz (7.27 ms) | 39.84 MHz (7.04 ms) |

**Video** (`make bench-video`), host nanoseconds, before then after: `compose_ns` 750,687–752,145 and 754,646–754,688, `copper_compose_ns` 771,812–773,791 and 772,979–773,542, `glyph_off_compose_ns` 752,833–753,916 and 755,458–757,146, `glyph_on_compose_ns` 1,281,896–1,289,270 and 1,287,708–1,289,812. `render_ns` and `blit_ns` are unchanged. The identity path costs about 0.4 % of a compose, within host spread. The bench has no remapped-region case yet; Task 6 owns the bench cases.

## 2026-11-29: Blitter v2, after Task 6 (branch blitter-v2)

Snapshot v15 with ABI 18, the LIBGFX Blitter v2 calls, the kernel's task-end region reset, and the bench cases of ADR 0031 §7. The emulator's hot paths are unchanged, so no change is expected. Each bench was run on its own.

**Emulator** (`make test-emulator-performance`), two runs: duel 39.35 and 39.30 MHz (p99 7.26 and 7.14 ms), panel 40.15 and 39.54 MHz (6.94 and 7.35 ms). Both are within the spread of the Task 5 entry.

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 731,896, `copper_compose_ns` 760,437, `render_ns` 2,975,812, `blit_ns` 210,145 for 1,579,040 edges, `glyph_off_compose_ns` 740,417 and `glyph_on_compose_ns` 1,272,833, all within spread. The new cases:

| Case | Blitter edges | CPU edges issuing | Host ns |
| --- | ---: | ---: | ---: |
| Full-page expand, 1024 × 768 from a 128-byte-stride 1-bit page | 890,912 | 132 | 5,739,250 |
| 1,000 lines up to 50 pixels each way, one queue | 149,334 | 138,425 | 845,250 |
| 200 icon copies, 32 × 32, one queue | 476,800 | 27,725 | 2,385,584 |
| Compose with four remapped regions (identity 735,145) | — | — | 767,333 |

The CPU edges are a hand-packed native program from load to HALT: ten register stores for the expand, and for a queue one MOVEW of the descriptors from RAM into scratch plus the BLIT_QUEUE store, about 11.5 edges per descriptor word, so 138 per entry. LIBGFX's `gfx_queue_add` costs more per entry, because it clips and stores each word; this bench does not measure it. The host column ticks the devices once per edge with nothing sampled in between, so it is mostly the per-edge tick cost, about 5 ns, not the Blitter's own work, and the machine's quiet-edge window skips most of these edges in a real run. Four remapped panes cost about 32 µs, 4 %, over the identity compose.

## 2026-11-29: Blitter v2, after the final fix wave (branch blitter-v2)

The final review's fixes: LIBGFX applies its logic mode on the CPU paths too (ruling B-R18), BLIT_QUEUE_CONTROL bit 0 is one-shot (ruling B-R19), and the tests and texts the review asked for. The emulator gains one register write when a queue starts waiting. LIBGFX's replace-mode spans keep their path behind one mode test. No change is expected. Each bench was run on its own.

**Emulator** (`make test-emulator-performance`), one run: duel 39.50 MHz with p99 frame work 7.55 ms, panel 40.28 MHz with 6.89 ms. Both are within the spread of the Task 6 entry.

**Video** (`make bench-video`), host nanoseconds: `compose_ns` 743,833, `copper_compose_ns` 779,604, `render_ns` 3,019,250, `blit_ns` 214,062 for 1,579,040 edges, `glyph_off_compose_ns` 754,541 and `glyph_on_compose_ns` 1,285,979, all within spread. The Blitter v2 cases are unchanged in edges: the expand 890,912 Blitter edges and 132 CPU edges (5,728,292 ns), 1,000 lines 149,334 and 138,425 (831,625 ns), 200 icons 476,800 and 27,725 (2,462,000 ns). Four remapped regions composed in 787,374 ns against 754,021 for the identity table, about 4 % more, as before.

## 2026-11-29: bus-idle counters (branch bus-idle)

Host-only counters of the edges the CPU leaves the main bus free (ABI v18, ruling I-R1), and their report from the benches. Findings are in [bus-idle-2026-11-29.md](bus-idle-2026-11-29.md). Each bench was run on its own.

**Emulator cost** (`make test-emulator-performance`), four runs each, alternating a build of 1640765 with this branch: duel 39.16, 38.67, 39.07 and 38.88 MHz before, 38.87, 38.48, 38.98 and 39.02 after; panel 39.68, 39.48, 39.58 and 39.73 before, 39.48, 39.39, 39.76 and 39.20 after. The means differ by 0.3 % and 0.4 %, within host spread. A first, branching version of the count cost about 2 %; the committed one is two branch-free adds on every edge.

**Free edges.** Idle edges present no transaction and latch none for the MIR. The prefetch share latches a prefetch on them, and the empty share nothing.

| Workload | Bench | Idle | Prefetch | Empty | Edges in idle runs ≥ 3 |
| --- | --- | ---: | ---: | ---: | ---: |
| Robo-Soccer duel | `test-emulator-performance` | 25.07 % | 7.78 % | 17.30 % | 13.28 % |
| 1024 × 768 panel | `test-emulator-performance` | 24.39 % | 8.00 % | 16.39 % | 11.63 % |
| Lisp REPL path, one `dotimes` form (mostly fixed REPL cost) | `bench-blocks` | 21.56 % | 7.25 % | 14.30 % | 9.57 % |
| Native ALU loop, cached stack | `bench-blocks` | 15.63 % | 15.62 % | 0.00 % | 0.00 % |
| MOVEW 4,096, RAM | `bench-blocks` | 34.26 % | 0.34 % | 33.93 % | 13.35 % |
| MOVEW 4,096, draw page | `bench-blocks` | 46.37 % | 0.28 % | 46.09 % | 12.25 % |
| MOVER 320 × 240, RAM | `bench-blocks` | 27.92 % | 0.34 % | 27.58 % | 5.73 % |
| MOVER 320 × 240, draw page | `bench-blocks` | 34.97 % | 0.31 % | 34.66 % | 5.60 % |

The run column for the duel and panel comes from `make bench-bus-idle`, which traces 30 more frames of each edge by edge. The other block-bench rows are unchanged by this branch.

## 2026-11-29: breakpoints and the sampled profile in the batch loop (branch claude/sleepy-tharp-0d75a9)

Breakpoints and a new default sampled profile run inside the C batch loop
(`cons32_machine_run_watched`, ABI v18, folded into v19 when merged with the sequencer); the
exact opcode profile stays as `{"mode": "exact"}`.
`make test-emulator-performance` gains `CONS32_EMULATOR_DEBUG`: `breakpoint` runs each sample as
`run_until` of one 16 MHz frame (266,667 clocks) with one breakpoint that never hits, as the
desktop debugger does; `profile` runs the default sampled profile (every 1,000 edges) and
`exact-profile` the exact one. Each run was on its own. Before is main at 33ac20f, where
breakpoints and any profile ran edge by edge in Odin.

| Mode | Duel before | Duel after | Panel before | Panel after |
| --- | ---: | ---: | ---: | ---: |
| No debugger | 36.15, 35.65 | 36.04 | 35.59, 36.68 | 36.65 |
| One breakpoint | 26.97, 27.18 | 34.97 | 27.96, 28.19 | 35.93 |
| Profile (before exact, after sampled) | 25.28, 25.58 | 34.79 | 25.57, 25.99 | 34.47 |
| Exact profile | — | 25.13 | — | 25.78 |

MHz; the after column is the first of three alternating rounds, the later two ran 5–10 % slower
across every mode as the host warmed, with the same order between modes. A breakpoint now costs
about 2–3 % and the sampled profile 3–6 %, against 24–30 % for the single-edge paths before. The
unwatched loop is unchanged within spread.

## 2026-11-29: CPU unit build, stack pops, -O3 (branch claude/sleepy-tharp-0d75a9)

Three host-only changes, each its own commit, with 600-vblank runs of the duel, panel and Lisp REPL images byte-identical to the base in snapshot, frame, audio, text and output. Findings and the ideas not taken are in [emulator-perf-2026-11-29.md](emulator-perf-2026-11-29.md). Each bench was run on its own.

**Emulator** (`make test-emulator-performance`), three rounds alternating the base (a585b15) and this branch: duel 33.54, 35.82, 34.87 MHz before and 48.49, 49.51, 49.07 after; panel 34.26, 36.76, 36.12 before and 50.24, 50.63, 51.08 after, about +41 % and +42 %. p99 frame work drops from 7.5–9.0 ms to 5.4–5.9 ms. With `CONS32_EMULATOR_DEBUG=breakpoint` the branch runs 45.0–49.0 and 46.8–50.9 MHz, and with `profile` 46.3–47.5 and 49.1–49.5.

**Lisp REPL** (`cons32-monitor --native build/kernel.c32n --disk build/bench-lisp-repl.img --vblanks 600`), wall time, three alternating runs: 4.60, 4.58, 4.45 s before, 3.36, 3.26, 3.27 s after.

**Video** (`make bench-video`): unchanged within spread, as its code is (compose 0.77–0.80 ms, glyph on 1.34–1.37 ms, render 3.1–3.3 ms), with identical edge counts.

## 2026-11-29: the batched debugger and CPU unit merged with the sequencer (branch merge-pr34)

PR #34 merged with main at a28ee4d, which adds the sequencer (ADR 0032, ABI 19, snapshot v16).
The watched run is main's run loop with the sequencer's list edges, and the CPU unit now holds the
list engine. 600-vblank monitor runs of the duel, panel and Lisp REPL images, each with the
shipped kernel and with `kernel-seq-bench.c32n`, whose disk and console paths use the sequencer,
are byte-identical to main in snapshot, frame, WAV, text, disk and output. Each bench was run on
its own, three rounds alternating main and the merge.

| Build, mode | Duel MHz | Panel MHz |
| --- | ---: | ---: |
| main a28ee4d, no debugger | 36.46, 36.38, 36.47 | 37.00, 36.71, 36.89 |
| merge, no debugger | 47.34, 47.27, 47.60 | 49.44, 48.32, 48.92 |
| merge, one breakpoint | 46.41, 46.08, 45.88 | 47.49, 48.14, 46.92 |
| merge, sampled profile | 46.56, 47.12, 47.38 | 46.32, 48.16, 48.19 |

About +30 % (duel) and +33 % (panel) over main with no debugger; a breakpoint costs 2–3 % and the
sampled profile 0–5 %. p99 frame work is 5.6–6.1 ms against 7.5–7.8 ms. The Lisp REPL boot and
600 vblanks take 3.31, 3.31, 3.36 s against 4.30, 4.34, 4.29 s on main. The merge runs a little
below PR #34's own 49–50.7 MHz; the sequencer's per-edge checks in main's loop are the likely
cause, not profiled.

## 2026-11-29: the same merge brought up to main at ca8f9bc (branch merge-pr34)

Main at ca8f9bc adds the durable guest workbench (PR #36). PR #36 changes no hardware, binding,
ABI or snapshot code, so the run loop and the watch are as above. With the same build number, the
merged tree builds the same kernel, system and bench images as main. 600-vblank monitor runs of
the duel, panel and Lisp REPL images, each with the shipped kernel and with
`kernel-seq-bench.c32n`, are byte-identical to main in snapshot, frame, WAV, text, disk and
output. One round, each bench run on its own:

| Build, mode | Duel MHz | Panel MHz |
| --- | ---: | ---: |
| main ca8f9bc, no debugger | 36.35 | 35.77 |
| merge, no debugger | 46.22 | 46.18 |
| merge, one breakpoint | 44.38 | 44.41 |
| merge, sampled profile | 45.12 | 45.36 |

About +27 % (duel) and +29 % (panel) over main in this round, which ran a few percent slower
across the board than the rounds above. The Lisp REPL boot and 600 vblanks take 3.40 s against
4.47 s on main.

## 2026-11-30: the loader's text check, table driven (branch fast-elf-check)

Every program load, and the boot stage for the kernel object, checks the object's packed `.text`
(`elf_text_scan` in `compiler/elf_text.c`, called from `kernel/elf.c`). It used to decode every
instruction through `elf_text_decode` with a switch per opcode, set one starts bit per
instruction and decode again for each relocation. It now looks each opcode byte up in one table
whose value both classes it and, by a signed compare with the extension byte, passes an ordinary
short instruction. The starts map is preset to every halfword, so only a long instruction touches
it, clearing its operand's two halfwords. Short transfers and long instructions leave the inner
loop. A relocation's long instruction is found by `elf_text_long`, which tests the start bit inline.
The new `make bench-loader` (`tools/loaderbench`, guest `tests/kernel/loader_bench.c`) times
`elf_parse` of two embedded objects in exact guest clocks.

| Measure | Before (8551235) | After | Speedup |
| --- | ---: | ---: | ---: |
| DUEL, 93,758 bytes of `.text`, clocks per byte | 387.6 | 79.2 | 4.9 × |
| DUEL `elf_parse`, clocks (ms at 16 MHz) | 36,339,407 (2,271) | 7,426,284 (464) | |
| HELLO, 6,946 bytes of `.text`, clocks per byte | 405.9 | 76.8 | 5.3 × |
| Boot to the console bench's first phase, clocks | 38,074,180 | 14,995,291 | 2.5 × |
| Panic kernel, boot to its halt, clocks | 37,527,988 | 14,759,578 | |
| Test kernel (`make test-kernel`), clocks to its halt | 671,257,302 | 488,200,019 | |

Of DUEL's 7.4 M clocks after, the walk is about 4.9 M, the `.rel.text` checks of 2,078 relocations
about 2.1 M and the symbols about 0.35 M, from a disposable split of the bench. The walk's inner
loop is 21 native instructions per ordinary instruction, near the floor for this compiler's code:
unrolling it, a byte-wide table and checking branch targets during the walk instead of after it
each gained under 1 %, so none was kept.

## 2026-11-30: Compiler peephole bundle (branch codegen-peephole)

Fix 3 of the [codegen study](codegen-study-2026-11-30.md): conditions as jumps (`&&`, `||`, `!`,
and an `if` that only breaks, continues or jumps branches straight to the target), `a != b` as
`SUB; JZ`, constant `JZ`, folded constants, shifts and narrowing, no mask before a narrow store,
a field update of a static or automatic object without `DUP`/`SWAP`, pure operands pushed in the
other order instead of swapped, `>=`/`<=` with a constant as one `ULT`, symbol plus offset as one
addend, `LOADB` for a zero test and no second bool normalisation. No ISA change.

| Measure | Before (473148d) | After | Change |
| --- | ---: | ---: | ---: |
| `make bench-loader`: DUEL `elf_parse`, clocks | 8,695,226 | 7,340,043 | −15.6 % |
| DUEL, clocks per `.text` byte | 82.2 | 78.1 | −5.0 % |
| HELLO `elf_parse`, clocks | 554,576 | 488,093 | −12.0 % |
| Boot to the loader bench's first check, clocks | 19,364,623 | 17,329,367 | −10.5 % |
| Boot to the console bench's first phase, clocks | 15,267,337 | 13,650,085 | −10.6 % |
| `cons32_putc`, no scroll, clocks | 721 | 711 | −1.4 % |
| Scroll, clocks | 41,206 | 40,153 | −2.6 % |
| ConClear, clocks | 67,588 | 58,991 | −12.7 % |
| Lisp REPL bench form, Return to `300`, edges (10,000-edge chunks) | 53,850,000 | 50,050,000 | −7.1 % |
| DUEL scenes in 120 vblanks (`test-emulator-performance`) | 93 | 92 | frame-paced |
| DUEL host MHz | 47.55 | 45.07 | host, noise and mix |
| `kernel.o` `.text`, bytes | 76,438 | 69,532 | −9.0 % |
| DUEL `.text`, bytes | 105,822 | 94,042 | −11.1 % |
| `LISP.o` `.text`, bytes | 147,192 | 126,668 | −13.9 % |

The loader figure falls for two reasons: the walk costs fewer clocks a byte and DUEL has 11 % less
`.text` to walk. The DUEL frame is paced by the scene wait, so its scene count does not move; the
host MHz figure measures the emulator, whose speed varies with the guest's instruction mix. The
REPL row is a copy of the `bench-blocks` REPL trace with 10,000-edge chunks instead of 1,000,000.

## 2026-11-30: stack exchange, phase 1 (branch stack-exchange)

[ADR 0033](../adr/0033-stack-exchange.md) adds `XCH n` and `PUT n`, makes `PICK n` read the
buffer for n ≤ 62 and makes `SWAP` one microword. The compiler is unchanged. The new
`make bench-xch` (`tools/xchbench`) runs the codegen study's hand loops as today's code and with
the new instructions, from the dispatch of a NOP before the code to one after it, and takes the
difference of 20 and 220 iterations.

| Loop, per unit | Today | Stack exchange | Change | Study's estimate |
| --- | ---: | ---: | ---: | --- |
| Loader walk, per instruction | 65 | 43 | −34 % | 43–45 |
| `memcpy` word loop, per word | 61 | 31 | −49 % | 30–40 |
| `check_relocations` loop with a stub callee, per entry | 385 | 256 | −34 % | about −160 with the real callees |
| `lisp_bitmap_has` and its call, less the 15-clock loop | 83 | 31 (no frame), 16 (inlined) | −63 %, −81 % | 84 to about 20 inlined |

Per instruction, straight-line from RAM with the entries on chip: `SWAP`, `XCH 1`, `XCH 5` and
`XCH 62` 1 clock; `PICK 5` with `PUT 6` or `DROP` 2 for the pair, against 9 for `LDL` with
`STL`. Far forms: `PICK 70` with `DROP` 10, `XCH 70` 14. `XCH 7` with depths 4 to 7 in RAM is 11,
one clock and four 3-edge fills.

The existing benches gain from `SWAP` and `PICK` alone, main 473148d against this branch:

| Measure | Main | Stack exchange |
| --- | ---: | ---: |
| `make bench-console`, `cons32_putc` no scroll, clocks per call | 721 | 666 |
| `make bench-console`, `ConPutAt`, clocks per call | 954 | 798 |
| `make bench-console`, boot to the first phase, clocks | 15,266,365 | 15,229,332 |
| `make bench-loader`, DUEL `elf_parse`, clocks | 8,695,230 | 8,658,961 |
| `make bench-loader`, boot to the first check, clocks | 19,363,649 | 19,326,814 |
| `test-emulator-performance`, duel and panel guest MHz, mean of two runs | 44.4, 45.9 | 44.0, 45.7 |

The host speed difference is within the run-to-run spread of about 1 MHz.

## 2026-11-30: Compiler: stack-resident locals (phase 2) (branch codegen-stack-locals)

[ADR 0034](../adr/0034-stack-resident-locals.md): cons32cc keeps up to 12 word locals of each
function on the data stack and reaches them with `PICK` and `PUT`. Parameters stay where the
caller pushed them, and a function with no frame access left drops `ENTER` and `LEAVE`. Default
on, `--no-stack-locals` to disable. Against main 204468f, each bench run on its own:

| Measure | Main 204468f | Stack locals | Change |
| --- | ---: | ---: | ---: |
| `make bench-loader`: DUEL `elf_parse`, clocks | 7,316,947 | 5,194,300 | −29.0 % |
| DUEL, clocks per `.text` byte | 77.8 | 55.5 | −28.7 % |
| HELLO `elf_parse`, clocks | 486,828 | 338,362 | −30.5 % |
| Boot to the loader bench's first check, clocks | 17,308,083 | 10,886,985 | −37.1 % |
| Boot to the console bench's first phase, clocks | 13,628,355 | 8,779,204 | −35.6 % |
| Console idle (handlers only), clocks | 769,801 | 646,433 | −16.0 % |
| `cons32_putc`, no scroll, clocks | 661 | 561 | −15.1 % |
| `cons32_puts` of 40 characters, clocks | 9,902 | 7,117 | −28.1 % |
| Scroll, clocks | 40,096 | 31,802 | −20.7 % |
| Print line that scrolls, clocks | 61,134 | 48,135 | −21.3 % |
| ConPutAt, clocks | 784 | 664 | −15.3 % |
| ConClear, clocks | 59,040 | 32,276 | −45.3 % |
| Lisp REPL bench form, Return to `300`, edges (10,000-edge chunks) | 48,270,000 | 27,670,000 | −42.7 % |
| `kernel.o` `.text`, bytes | 69,544 | 68,648 | −1.3 % |
| DUEL `.text`, bytes | 94,042 | 93,568 | −0.5 % |
| `LISP.o` `.text`, bytes | 126,668 | 126,504 | −0.1 % |
| DUEL scenes in 120 vblanks (`test-emulator-performance`) | 86 | 87 | frame-paced |
| `test-emulator-performance`, duel and panel host MHz, mean of two runs | 46.2, 48.0 | 42.8, 47.1 | host |

The emulator runs about 7 % fewer guest edges a second on the duel, whose mix now has more
`PICK` and `PUT` and fewer frame accesses. Each task takes 29–43 % fewer edges, so host time per
task still falls. The longest interrupts-off span of every console row is shorter: idle 1,738 → 1,297, `putc`
2,156 → 1,636, `puts` 8,767 → 6,255, scroll 5,273 → 3,762, Print line 8,733 → 6,225, ConPutAt
2,143 → 1,606 and ConClear 8,148 → 4,938 clocks.

Against the combined baseline of PR #41 (main 473148d), the loader is −40.3 %, boot to the console
bench's first phase −42.5 %, `putc` −22.2 %, ConPutAt −30.4 %, ConClear −52.2 % and the REPL form
−48.6 %. Phase 2 alone adds 29–43 points, where the study's estimate was 9 points on the REPL and
8 on boot and the loader: each access costs 1 clock, the bottom of the study's range, and the
prologue `STL`s and most `ENTER`/`LEAVE` pairs go as well.

`make bench-xch` now also compiles the study's loops in C (`tools/xchbench/cc-*.c`), per unit:

| Loop | Hand-written, stack exchange | Compiled, stack locals | Compiled, `--no-stack-locals` |
| --- | ---: | ---: | ---: |
| Loader walk, per instruction | 43 | 46 | 67 |
| `memcpy` word loop, per word | 31 | 33 | 57 |
| Relocation loop, stub callee, per entry | 256 | 193 | 326 |
| `lisp_bitmap_has` with its loop, per call | 46 | 56 | 104 |
| The bitmap loop alone | 15 | 12 | 22 |

The slot cap: 6 slots gave the REPL form 31,850,000 edges and the loader 5,325,321 clocks, 16
slots 27,630,000 and 5,179,258, within 0.3 % of 12 on every row.
