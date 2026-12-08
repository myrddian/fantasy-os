<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Sound Software (Plan S2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A HolyC32 MOD player and a synth demo that run as programs on the Phase 5c kernel. The player loads a `.mod` from the FAT-simple disk and plays it on the ADR 0012 sound device. An original generated test MOD and agent-checkable tests prove both.

**Architecture:**
- **Player core.** It is pure HolyC32 over a byte buffer: it parses the MOD and steps the tracker per tick, producing channel register writes. It has no kernel or I/O dependency, so kernel-free compiler test programs can test it.
- **Kernel front end.** A thin layer opens the file, uploads the samples and drives the tick.
- **Test MOD.** An Odin host tool generates it at build time, and `cons32-disk` packs it into the disk image.

**Tech Stack:** HolyC32 via `cons32cc`, Odin (`tools/modgen`), POSIX sh, jq, the Phase 5c kernel and `cons32-disk`.

**Spec:** [ADR 0012](../../adr/0012-sound-system.md), the [sound design](../specs/2026-11-26-sound-design.md) and `spec/devices/mmio-v3.md` from [Plan S1](2026-11-26-sound-hardware.md). Kernel interfaces come from `spec/abi/kernel-v1.md`, `spec/abi/elf-v1.md` and `spec/disk/fat-v1.md`, as merged by Phase 5c ([ADR 0011](../../adr/0011-phase5c-kernel.md)).

## Preconditions

- Plan S1 is merged, and Phase 5c is merged to `main` with its kernel, ELF loader, shell, `cons32-disk` and the kernel core interface.
- Task 3's kernel interfaces and tick driver are recorded in its kernel interface binding below.

## Global Constraints

- **Format:** ProTracker-style MOD, 31 instruments, with the tag at byte 1080: `M.K.`, `M!K!` or `4CHN` for 4 channels, and `8CHN` for 8. 64 rows per pattern, 4 bytes per cell. Sample lengths, loop starts and loop lengths are big-endian words. A loop length of 1 word means no loop.
- **Pitch:** `RATE = 5270959 / period`, which is ⌊3,546,895 × 65,536 / 44,100⌋, the PAL Paula clock. Finetune uses the standard 16-step period table. Clamp period to 113–856 (B-3–C-1) for slides.
- **Timing:** speed (ticks per row) defaults to 6 and tempo to 125 BPM. The tick period is `40000000 / BPM` CPU edges (320,000 at 125 BPM, 50 Hz).
- **Panning:** for 4 channels, the layout is L R R L with PAN 64, 192, 192, 64 (an original softening of hard pan). For 8 channels it is L R R L L R R L.
- **Volume:** MOD volume 0–64 maps to `VOLUME = v × 255 / 64`.
- **Effects supported:**
  - 0 arpeggio, 1 and 2 portamento, 3 tone portamento, 4 vibrato, 5 (3 plus A), 6 (4 plus A)
  - 9 sample offset, A volume slide, B position jump, C set volume, D pattern break, F speed/tempo (below 32 is speed)
  - E1 and E2 fine portamento, E6 pattern loop, E9 retrigger, EA and EB fine volume slide, EC note cut, ED note delay, EE pattern delay
  - All others are ignored. List them in `examples/sound/README.md`.
- **Sample swaps:** a new instrument without a note is queued through the pending registers, so it starts at the current sample's end. A note retriggers with play = 1.
- **Language:** HolyC32 per `spec/lang/holyc32-v1.md`, under the 400/100-line limits. Split it into `mod_parse.HC`, `mod_period.HC`, `mod_effects.HC`, `mod_tick.HC` and `modplay.HC`.
- **Test values:** derived by hand from the format and this plan, never from running the player.
- **Commits:** one per task, with the trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Nothing is pushed or merged without the owner.

## Review Focus

1. **A MOD with a sample whose loop runs past its length**, which is common in real files: clamp the loop to the length instead of failing the play write. Pinned in Task 2 (`mod_parse_clamps_loop`).
2. **Pattern break and position jump on the same row,** and a break to a row beyond 63: follow ProTracker, where the jump takes the order and the break takes the row, and clamp to 0. Pinned in Task 2 (`mod_tick_jump_and_break`).
3. **A truncated or non-MOD file:** the player prints an error and exits without touching the sound device. Pinned in Task 3 (`modplay_rejects_bad_file`).
4. **A sample set larger than 2 MiB of sample RAM:** load what fits, print a warning, and leave instruments that do not fit silent. Pinned in Task 2 (`mod_layout_overflow`).
5. **Exiting the player** with Ctrl-C or task kill must stop all 8 channels and release all voices, so no tone hangs. Pinned in Task 3 (`modplay_kill_silences`).

---

### Task 1: Original test MOD generator

**Files:**
- Create: `tools/modgen/main.odin`. It writes a deterministic 4-channel `M.K.` MOD to stdout with 3 synthesized 8-bit instruments (a sine-like lead of 32 points looped, a square bass of 64 points looped, and a noise drum of 2,048 points one-shot from an LFSR) and 2 patterns, using effects 0, 3, 4, A, C, F and E9.
- Modify: the Makefile (`build/cons32-modgen` and `build/test.mod`) and `docs/provenance/sources.md` (record it as original generated work)
- Test: `tests/integration/modgen.sh`

- [ ] **Step 1:** Write `modgen.sh`. Check that the file size is 1084 + 2 × 1024 + the sample bytes, computed by hand from the lengths above, that bytes 1080–1083 are `M.K.`, that the song length byte at 950 is 2, and that two runs give identical output.
- [ ] **Step 2:** Run it, expecting FAIL. Implement the tool. Run it, expecting PASS. Commit `tools: original test MOD generator`.

### Task 2: Player core (kernel-free)

**Files:**
- Create: `system/sound/mod_parse.HC` (the header, instruments, order table and sample-RAM layout), `mod_period.HC` (period, finetune and RATE), `mod_effects.HC` (per-tick effect state) and `mod_tick.HC` (the row and tick state machine, writing channel registers through `CONS32_CHANNEL_*`)
- Test: `tests/compiler/programs/mod_*.HC`. Each test builds a tiny MOD in a byte array in code and uses `with:` to pull in the player files.

**Interfaces:**
- Produces:
  - `class ModSong`
  - `Bool ModParse(ModSong *song, U8 *data, U32 size)`
  - `U32 ModLayout(ModSong *song, U32 sram_bytes)`, which returns the bytes used and marks instruments that do not fit
  - `U0 ModUpload(ModSong *song, U8 *data)`, which writes through SRAM_ADDR and SRAM_DATA
  - `U0 ModStart(ModSong *song)`
  - `U32 ModTick(ModSong *song)`, which returns the CPU edges until the next tick
  - `U0 ModStop(ModSong *song)`, which stops channels 0–7

- [ ] **Step 1: Write failing test programs.** Each halts with an `expect:` value derived by hand:
  - `mod_parse_header`: the channel count, song length and instrument 1's length, loop start and loop length, packed into a checksum word.
  - `mod_parse_clamps_loop`: an instrument with loop start 10, loop length 20 and length 16 words is clamped to a loop of 6 words, or 12 points.
  - `mod_period_rate`: period 428 (C-2) gives RATE 12,315 (5,270,959 / 428), and finetune −1 uses the table period.
  - `mod_tick_row_effects`: after `ModStart`, the RATE, VOLUME and CONTROL of channel 0 after ticks 0–5 of a row with effect A (slide up 2) and then 4 (vibrato), compared with hand values.
  - `mod_tick_jump_and_break`: as in Review Focus 2.
  - `mod_layout_overflow`: with `sram_bytes` = 1000 and instruments of 600 and 600 bytes, the second is marked silent.
- [ ] **Step 2:** Run `make test-compiler`, expecting FAIL. Implement the task. Run it, expecting PASS. Commit `sound: HolyC32 MOD player core`.

### Task 3: Kernel MOD player program

**Files:**
- Create: `system/sound/modplay.HC`, built as an ELF program for the kernel, and `examples/sound/README.md` (usage and the effect list)
- Modify: the Makefile (build `modplay`, and put `build/test.mod` and the programs into the shipped disk image with `cons32-disk`) and `tests/integration/` (a kernel sound test, `sound_kernel.sh`)

**Kernel interface binding** ([kernel-v1](../../../spec/abi/kernel-v1.md)):
- Consumes: `ModParse`, `ModLayout`, `ModUpload`, `ModStart`, `ModTick` and `ModStop` from Task 2
- `FileRead` reads the header and reports the file size. `FileReadAt` reads pattern and sample ranges. Both work with absolute paths and paths relative to the task's directory. `malloc` and `free` use the task heap for one sample staging buffer.
- `Print` reports playback status and errors. `TaskInfo`, `GetChar` and `KeyAvail` handle the foreground prompt and Ctrl-C. The kernel associates a cooperative sound claim with the task using `SoundAcquire` and clears playback through task cleanup on normal exit, kill or trap.
- **Tick driver:** `TimeMs` and `TaskSleep` use the kernel's 10 ms tick. The player schedules cumulative deadlines and carries fractional intervals. The kernel owns IRQ dispatch and exposes no task timer hook.

- [ ] **Step 1:** Write `sound_kernel.sh`. Boot the kernel with the shipped disk under MCP and `console_type` the shell command that runs `modplay` on the test MOD. Then check:
  - `sound_measure` over 16,000,000 clocks has `nonsilent_frames` > 40,000 and both `peak_left` and `peak_right` > 0.
  - `sound_inspect` shows channels 0–3 with the RATE of the first row's periods, from the generated pattern and the RATE formula.
  - `modplay_rejects_bad_file`: running it on a text file prints the documented error and `sound_inspect` shows every channel stopped.
  - `modplay_kill_silences`: killing the task from the shell leaves every channel stopped and every voice gate clear.
- [ ] **Step 2:** Run it, expecting FAIL. Implement the task. Run `make test`, expecting PASS. Play `build/test.mod` and one `.mod` the owner supplies on the desktop by hand. Commit `sound: kernel MOD player`.

### Task 4: Synth demo

**Files:**
- Create: `system/sound/synthdemo.HC`, a kernel program of about 30 seconds. It plays a bass on voices 0–1 (saw, filtered low-pass with a cutoff sweep), a lead on voices 2–3 (pulse with width modulation from voice 3's ENV readback), a drum on voice 4 (noise with a fast decay), a sync lead on voices 5–6, and a ring-modulated bell on voice 7.
- Modify: the disk image contents and `sound_kernel.sh`

- [ ] **Step 1:** Add the test. After launching `synthdemo`, `sound_measure` over 16,000,000 clocks is non-silent on both sides, and `sound_inspect` shows FILTER_CUTOFF changing between two samples taken 4,000,000 clocks apart and voice 5's sync bit set.
- [ ] **Step 2:** Run it, expecting FAIL. Implement the task. Run it, expecting PASS, and listen on the desktop. Commit `sound: synth demo`.

### Task 5: Docs and the full check

- [ ] **Step 1:** Update the README (how to play a MOD on the desktop) and ADR 0012 (status "Accepted. Implemented"), and add a Phase 5 roadmap line. Run `make test` and `make test-desktop`, expecting both to PASS. Commit `docs: sound software status`. Ask the owner before any push or merge.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
