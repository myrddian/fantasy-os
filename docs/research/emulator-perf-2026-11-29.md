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
| Stack pops by word loops, not `memmove`/`memset` | 46.2 | 49.0 | Same buffer contents; one routine. |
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
