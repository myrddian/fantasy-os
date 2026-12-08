<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Emulator host performance, 2026-11-29

The owner asked where the emulator's host time goes and for the clear, low-risk ways to make it faster, with guest behaviour kept bit-exact: the same edge counts and device timing, the same snapshots, deterministic replay, and the C model as the reference. Branch claude/sleepy-tharp-0d75a9, M1 Max reference host, after the batched debugger work in the same branch. Timing is measured, never asserted.

## Method

- Host profiles with macOS `sample` (1 ms) on `cons32-emulatorbench` (the Robo-Soccer duel and the 1024 × 768 panel), on `cons32-monitor` booting `build/bench-lisp-repl.img`, and on `cons32-videobench`.
- Speed from `make test-emulator-performance` (guest MHz over 120 measured frames), alternating the base build and the candidate, each run on its own; Lisp as wall time of `cons32-monitor --vblanks 600` on the REPL image.
- Behaviour: `PATH=/usr/bin:$PATH LC_ALL=C make test` for each change, including the snapshot round-trip and scalar-against-batched edge tests, plus 600-vblank monitor runs of the duel, panel and Lisp images whose snapshot, frame, WAV, text and console output were compared byte for byte with the base build. Every landed change matched.

## Where the time goes

Before the changes, the duel's top-of-stack samples (5,635 in 8 s) were spread over the CPU model: `cons32_sequencer_edge` 9 %, `run_edges` 7 %, `retire` 7 %, `unit_poll` 6 %, `stack_apply` 5 %, `fetch_dispatch` 4 %, `fetch_prefetch` 4 %, `cons32_alu` 3.5 %, `cons32_memory_cycle` 3.5 %, and some 30 more routines of 1–3 % each. libc `memmove`, `memset` and their stubs, called from `stack_apply`, took 3.3 %. The Lisp REPL boot had the same shape. Device work did not appear: the quiet-edge window already defers the device counters on running edges as well as parked ones, and `sound_voice_frame` and the video tick were each under 0.2 %.

So the cost was not one hot spot but the call overhead and lost optimisation between many small routines in separate translation units, which the compiler could not inline across.

## Landed

Each is its own commit, verified as above. Guest MHz, means of three alternating rounds.

| Change | Duel | Panel | Risk |
| --- | ---: | ---: | --- |
| Base (after the batched debugger) | 34.7 | 35.7 | — |
| CPU and memory as one translation unit (`build/cpu-unit.c`) | ~45.9 | ~47.7 | Build only. Same sources and flags. A future static-name or macro clash in `hardware/cpu` or `hardware/memory` fails the build loudly; the coding standard says so. |
| Stack pops by word loops, not `memmove`/`memset` | 46.2 | 49.0 | Same buffer contents; one routine. At `-O3` clang turns the loops back into `memmove` and `bzero` calls (about 2 % of samples); keeping them inline with `__attribute__((no_builtin))` measured no difference, so the gain of this step holds at `-O2` only. |
| `-O3` for the CPU unit only | 49.0 | 50.7 | Compiler flag on well-defined C; the devices and the compiler keep `CFLAGS`. |
| **All three** | **+41 %** | **+42 %** | |

With one breakpoint set the duel and panel now run at 47–49 MHz, and with the sampled profile at 47–49 MHz. The Lisp REPL boot and 600 vblanks (about 160 M edges) take 3.30 s against 4.54 s, 1.38× faster. The video bench is unchanged, as its code is: compose 0.78 ms, compose with the glyph plane 1.35 ms, render 3.2 ms.

## Not landed, ranked by expected gain against risk

| # | Idea | Expected gain | Risk | Notes |
| --- | --- | --- | --- | --- |
| 1 | Profile-guided optimisation of the CPU unit (`-fprofile-instr-generate`, then `-fprofile-instr-use` from a duel and Lisp run) | 5–15 % | Low for behaviour, medium for the build: a two-stage build and a profile that must stay out of the repository | The best next step. Branch layout in `cons32_sequencer_edge` and `unit_poll` is what is left on top. |
| 2 | The exact opcode profile in C, as the sampled one is | exact mode 25 → about 45 MHz | Low–medium: an ABI addition and a histogram buffer | Only matters for `--profile` and `{"mode": "exact"}`. |
| 3 | A ring-buffer data stack instead of shifting entries on every push and pop | 2–4 % | Medium: the home-address, coherence write-back and spill logic index by depth, and the snapshot must keep its TOS-first layout through a mapping | The pop shift is gone already; the push shift is a short loop. |
| 4 | `-mcpu=apple-m1` (or `native`) for the CPU unit | 1–4 %, unmeasured | Low for behaviour, but the binaries stop being portable | Only behind an opt-in variable. |
| 5 | Compose off the emulator thread, or skip composing unchanged frames | 4–8 % of a core at 60 Hz (0.78–1.35 ms a frame) | Medium: the frame must still be the guest's at vblank, and threads touch the device state | The desktop composes on the emulator thread each frame. Harmless at the 16 MHz real-time target, but it caps unpaced runs. In compose, `video_background_sample_row` (25 %) and `video_sprite_sample` (12 %) lead, and Odin `bounds_check_error` in the bench harness itself shows 9 %. |
| 6 | Devices in the unit too, or full LTO | under 1 % | Low | Devices are not hot. LTO cannot be used today: Odin's linker fails on Apple clang bitcode ("Unsupported stack probing method"), and `clang -r -flto` keeps bitcode. The unity build gets the same inlining. |
| 7 | Pointer to the decoded microword instead of copying it into the MIR | negligible | Medium | `Microinstruction` is 18 bytes, and the copy keeps the latched MIR right if the control store is rewritten under it. Not worth it. |

Checked and found not to matter: the C/Odin boundary (one `cons32_machine_run` call per batch, per frame in the desktop; per-edge observation only on single steps, bus traces and the exact profile), avoidable work per vblank in the machine (none found beyond composition), and the sound mixer (under 0.2 % of the duel).

## JIT-compiling the microcode

The owner asked for an assessment of compiling the microcode on the host, from cheapest to most ambitious. None is implemented.

### Where the time is now

The duel on this branch's build (unity, `-O3`), 3,200 top-of-stack samples in 8 s. Inlining at `-O3` folds callees into callers, so the buckets are approximate.

| Bucket | Routines | Share |
| --- | --- | ---: |
| Microword sequencing and execute | `cons32_sequencer_edge`, `retire`, `unit_apply`, `cons32_alu`, `retire_fault` | 46 % |
| Bus unit and memory | `unit_poll`, `unit_read_m`, `unit_sample`, `latch_own`, `cons32_memory_cycle` | 23 % |
| Native fetch and decode | `fetch_dispatch`, `operand_kind`, `fetch_bad_instruction`, `unit_prefetch` | 14 % |
| Batch loop (bus response, quiet window, idle counters inlined) | `run_edges` | 9 % |
| Data stack buffer | `stack_apply` and its `memmove`/`bzero` | 8 % |
| Devices, video and sound ticks | | under 1 % |

At 49 MHz an edge costs about 20 ns, some 65 host cycles. No composition runs in this bench; the desktop adds 0.8–1.4 ms a frame on top (row 5 above).

### 1. Pre-decoded dispatch

This exists already. `cpu->decoded_control[]` holds the decoded `Microinstruction` of every control-store address, `cons32_cpu_write_control` and the loaders refresh it, and `load_mir` copies the 18-byte entry into the MIR. Nothing decodes a microword on the per-edge path, and the copy is cheap; it also keeps the latched MIR right when the control store is rewritten under it. The dispatch table is read directly. **Gain: none left.** A step further, a handler pointer per control-store address chosen by `seq`, `alu`, `dest_kind`, `stack` and `mem` (threaded code in C), would replace the switches in `retire`, `unit_apply` and `write_destination` with one indirect call. Estimate 5–10 % of the 46 % bucket, so 3–5 % overall. Low risk and a few hundred lines, but profile-guided optimisation (row 1 above) gets much of the same branch layout for less.

### 2. Fused superblocks

Runs of microwords with no bus access and no flag-dependent branch, compiled into one host routine that still advances one edge per microword. The bus-idle measurements bound it ([bus-idle-2026-11-29.md](bus-idle-2026-11-29.md)). Only 25 % of duel edges present no transaction and latch none for the MIR. On 8 points of that the prefetch unit latches anyway, which a block must still model edge by edge. Only 13 % of edges lie in idle runs of 3 or more, and 10 % in empty runs of 3 or more. A block would cover at most about a tenth of the edges. If it made those edges free the gain would be about 11 %; halving their cost, which is more realistic, is about 5 %.

The devices can be batched over a block with the existing quiet-edge window. It already defers the device counters on running edges, with `pending` and `quiet` in `run_edges`. A block would end where `quiet` reaches zero, which is the next device event or interrupt-level change, and at a breakpoint dispatch or sample edge. IRQ cannot change inside the window, so sampling it per edge stays exact.

It must also preserve:
- the bus-idle counters, as a count per fused edge;
- `CONS32_CLOCKS` and the retired count;
- the write-back state of the stack;
- mid-microword snapshots, by ending blocks at every host return.

**Risk:** medium. It needs a second execution path for the same microwords and differential tests against the single-edge C model. **Size:** about 1,000 lines. **Gain:** 5–10 %, below the PGO estimate.

### 3. Full JIT of native-opcode handlers

Host machine code per native opcode, or per native basic block, on macOS ARM through `MAP_JIT`, with `pthread_jit_write_protect_np` toggling W^X and an instruction-cache flush after each write. To keep edges bit-exact, the generated code must still step every edge's bus request, wait state and refusal, the prefetch queue, the stack buffer's fills, spills and coherence write-back, fault point 1 and 2 checks, and interrupt sampling at NATIVE boundaries. That is the 23 % bus bucket, most of the 14 % fetch bucket and the 8 % stack bucket. Only the interpretation in the 46 % bucket goes away: the switches over decoded fields and the generic datapath, perhaps half of it.

**Estimate:** 1.3–1.6×, against the 1.41× this note already landed with three build-level changes.

It must also handle invalidation:
- on control-store and dispatch-table writes;
- on guest RAM writes to native code, which the CPU already snoops for its prefetch queue, through `cons32_cpu_snoop_ram_write` from host debugger writes;
- on any change of native mode.

Snapshots, breakpoints, the sampled profile and the bus-idle counters need exits at every edge boundary they can observe.

**Risk:** high. It is a second CPU implementation in generated code, and every future microcode or native ISA change, and new ISA versions still replace old ones, has to land twice. **Size:** several thousand lines plus a code generator per host architecture. The C model would stay the reference only through constant differential testing.

### Recommendation

None of these as the next step. The emulator now runs the duel at about 49 MHz against a 16 MHz real-time target, three times headroom, and the debugger and sampled profile keep it there. The next follow-up, if speed is wanted, should be profile-guided optimisation of the CPU unit (5–15 %, build-only, behaviour unchanged). After that, threaded per-address handlers in C (3–5 %) are the only microcode-compilation variant whose gain is worth its risk. Superblocks are capped near 10 % by the bus-idle statistics. A native-opcode JIT is a large second implementation for perhaps 1.5×; reconsider it only if the real-time target rises well past the current headroom.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
