<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 sound system design

**Date:** 2026-11-26 · **Status:** approach chosen by the owner; plans [S1](../plans/2026-11-26-sound-hardware.md) and [S2](../plans/2026-11-26-sound-software.md) · **ADR:** [0012](../../adr/0012-sound-system.md)

## Intent

Games on CONS-32, written in Lisp (later) and HolyC32 (now), need real sound: music and effects. The user wants a mix of two classic ideas. One is an Amiga-style sample system, expanded to 16 bits and 44.1 kHz with 8 tracks, with enough hardware to play a MOD file but not every Amiga quirk. The other is a SID-style 80s synth chip. Both are mixed into one stereo output.

Today's audio (Phase 4, [mmio v1 "Audio"](../../../spec/devices/mmio-v1.md), ADR 0008) is eight square-wave voices, mono, 32 kHz. This design replaces it.

**Success (the user's bar):** a MOD player written for CONS-32 (HolyC32, compiled by `cons32cc`) plays a 4- or 8-channel `.mod` from the disk image on the desktop, and a short demo tune plays on the synth voices. Both are exercised by `make test` and `make test-desktop`.

## Goals

- 8 sample channels reading 8-bit or 16-bit signed PCM from a dedicated sample RAM, with start, length, loop, fixed-point rate, volume, pan and an end/loop interrupt.
- 8 SID-style synth voices: pulse (variable width), saw, triangle, noise; ADSR envelope with gate; ring modulation and hard sync; one shared resonant filter.
- Stereo 16-bit mixed output at exactly 44,100 Hz average from the 16 MHz nominal clock.
- An audio IRQ source on the interrupt controller.
- Host support: desktop plays stereo 44.1 kHz; the monitor exports a WAV of a whole run; MCP can inspect sound state and measure output so an agent can test sound.
- A small C/HolyC32 header for the registers, a HolyC32 MOD player and a synth demo, and an original generated test MOD.

## Non-goals

- DMA from main RAM or any second bus master. The bus keeps one master (bus memory v2).
- Amiga quirks: period-based timing, hard-panned channel pairs, 8-bit DAC, per-channel attach/modulation, the LED filter.
- Exact SID emulation: combined waveforms, the 6581/8580 filter curves, envelope bugs (ADSR delay bug), digi tricks through the volume register.
- MOD effects in hardware. Vibrato, slides, arpeggio, retrigger and the like stay in the player.
- Formats beyond ProTracker-style MOD (no XM/S3M/IT), sample compression, reverb or echo.
- Changes to the CPU (`hardware/cpu/`), native microcode or memory bus.

## Anti-goals

- A model that an FPGA could not reproduce cycle-for-cycle (for example, hidden free reads of main RAM, floating point, unbounded per-sample work).
- Non-determinism: identical host events at the same edges must give identical samples.
- Replicating a specific chip's register map. The register layout is original, inspired by Paula and the SID.

## Constraints

- C17 hardware model in `hardware/devices/`, caller-owned state in the canonical device byte array, deterministic per-edge ticks, no I/O or allocation (coding standard).
- File limits 300/400 lines, functions 60/100; split audio into files by responsibility (sample RAM port, channels, synth voices and envelopes, filter, mixer and output ring, register decode).
- MiSTer-class FPGA (DE10-Nano). Sample RAM is a region of the board's SDRAM owned by the sound core. Per output sample the core has about 362 clocks to time-multiplex 16 sources, which is ample.
- Parallel Phase 5c (kernel) uses ADR 0011, ABI v7, snapshot v5, native ISA v3. This work uses ADR 0012, **ABI v8**, **snapshot v6**, **peripherals v3**, and expects to rebase over 5c's changes to snapshot code, Makefile, README and the MCP tool files.

## Approaches considered

- **A · DMA from main RAM (Amiga style).** Channels read guest RAM by stealing bus slots. Authentic and copy-free, but it makes the audio core the first second bus master: a new bus version with arbitration, scheduler changes, CPU timing that varies with active channels, and overlap with the files Phase 5c is changing.
- **B · Dedicated sample RAM in the sound device (Gravis Ultrasound / SNES style). Chosen by the user.** The CPU loads samples through an address register and an auto-incrementing data port. Bus, CPU timing and scheduler are untouched and the design stays in `hardware/devices/`. Cost: a load copy (about a quarter of a second for a 500 KB MOD) and a fixed sample memory size.
- **C · Emulator reads RAM for free.** Rejected: no FPGA can do this, so the model would lie.

## Design

### Placement and versions

- Peripherals v3 (`spec/devices/mmio-v3.md`): v2 plus the sound device. The v1 voice block `F0053000–F005303F` is retired and returns bus ERROR.
- The sound device occupies `F005B000–F005BFFF`. Addresses in it that name no register return ERROR. All sound registers are aligned full-word accesses.
- Sample RAM: **2 MiB**, byte-addressed `0–1FFFFF`, private to the sound device and not on the CPU bus.

### Output clock

- An accumulator advances by 44,100 on every device tick (each active edge). When it reaches 16,000,000 it subtracts 16,000,000 and the mixer emits one stereo frame. This gives exactly 44,100 frames per 16,000,000 edges, with frames 362 or 363 edges apart. The accumulator is device state.
- The output ring holds **4,096 stereo frames** (L then R, i16). A full ring drops the oldest frame, as v1 does.

### Sample RAM port

| Register | Access | Meaning |
| --- | --- | --- |
| `SRAM_ADDR` | R/W | Byte address in sample RAM; bits 1:0 must be zero, at most `1FFFFC`, else ERROR |
| `SRAM_DATA` | R/W | Reads or writes the little-endian word at `SRAM_ADDR`, then adds 4 (wrapping at 2 MiB) |

Loading takes one register write per 4 bytes. Channels read sample RAM in the mixer only; a port write and a channel read on the same edge see the write (the port is evaluated before the tick, by the existing bus-then-tick order).

### Sample channels (8)

Per channel, one block of registers (exact offsets are the builder's):

| Register | Meaning |
| --- | --- |
| `START` | Byte address of the sample |
| `LENGTH` | Length in sample points (not bytes), 0 = silent |
| `LOOP_START` | Loop start in points, relative to `START` |
| `LOOP_LENGTH` | Loop length in points; 0 = one-shot |
| `RATE` | Step per output frame, unsigned 16.16 fixed point (`0x00010000` plays at 44.1 kHz); at most `0x00080000` |
| `VOLUME` | 0–255 |
| `PAN` | 0 (left) to 255 (right); 128 = centre |
| `CONTROL` | bit 0 play (write 1 to start from point 0, 0 to stop), bit 1 16-bit format, bit 2 IRQ on end/loop |
| `POSITION` | Read-only: current integer point |

- **Playback.** The position is a 32-bit point index plus a 16-bit fraction. Each frame the channel reads the point at the integer position (nearest point, no interpolation, in the Amiga spirit), then adds `RATE`.
- **The end point.** Without a loop the end is `LENGTH`. With a loop the end is `LOOP_START + LOOP_LENGTH` (ProTracker semantics: once looping, the loop end is the real end, and points past it are never played). Reaching the end is an *end event*. *(Answered at the builder check: my call.)*
- **At an end event,** in this order: (1) if a pending set of sample registers exists (see re-latching) it becomes active and the position restarts at point 0 of the new sample plus the overshoot; (2) otherwise, with a loop, the position wraps to `LOOP_START` plus the overshoot modulo `LOOP_LENGTH`; (3) otherwise the channel stops (play bit clears). So a one-shot with a pending sample carries on into it, as Paula does. *(My call.)*
- **Validation.** Single-register writes check their own range (`START` and sample extent inside 2 MiB, `RATE` limit, `VOLUME`, `PAN`) and return bus ERROR, changing nothing, when out of range. The combined checks (loop end ≤ `LENGTH`, sample end inside 2 MiB, even `START` for 16-bit) are made when a set is latched: a play = 1 write that would latch an invalid set returns ERROR and changes nothing; a pending set that is invalid at its end event is discarded and the channel behaves as if none were pending. Snapshot restore applies the combined checks to a playing channel’s active set. It checks pending and stopped sets field by field so a snapshot can capture the guest partway through programming a new sample. *(My call.)*
- **8-bit points** scale to 16 bits by shifting left 8. 16-bit points are little-endian.
- **Retrigger and re-latching.** Each channel holds an *active* and a *pending* copy of `START`, `LENGTH`, `LOOP_START` and `LOOP_LENGTH`, plus a pending flag. While stopped, writes go to both. While playing, writes go to the pending copy and set the flag; it becomes active at the next end event, which is how a MOD player swaps a sample cleanly (the useful part of Paula's double buffering). Writing play = 1 latches the current register values as active, clears the flag and restarts at point 0. `RATE`, `VOLUME` and `PAN` take effect at the next frame. Reads return the most recently written (pending if set) value. *(My call.)*
- **Interrupt.** With bit 2 set, every end event sets that channel's bit in `SOUND_STATUS` and raises the sound IRQ source, once per end event (a channel has at most one end event per frame, since `RATE` ≤ 8 and the minimum loop is enforced at 8 points). A guest can stream long audio by looping over a buffer and refilling one half per interrupt, or by queueing the next buffer as pending.

### Synth voices (8), SID-style

| Register | Meaning |
| --- | --- |
| `FREQ` | 24-bit phase accumulator step per output frame; frequency = `FREQ` × 44,100 / 2^24 Hz |
| `PULSE_WIDTH` | 12 bits, the pulse compares against the top 12 phase bits |
| `CONTROL` | bit 0 gate, bit 1 sync (with the previous voice, voice 0 syncs to voice 7), bit 2 ring mod (triangle by the previous voice's MSB), bit 3 test (holds phase at 0 and resets noise), bits 7:4 waveform select: one of triangle, saw, pulse, noise (one-hot; zero or several bits = silence, no combined waveforms) |
| `ATTACK_DECAY` | 4-bit attack, 4-bit decay rate indices |
| `SUSTAIN_RELEASE` | 4-bit sustain level, 4-bit release rate index |
| `VOLUME` | 0–255 output level after the envelope |
| `PAN` | 0–255 as for channels |
| `ROUTE` | bit 0 through the filter |
| `ENV` / `OSC` | Read-only: current 8-bit envelope level and top 8 bits of the waveform output (for game modulation, like SID's voice 3 readback) |

- **Oscillator.** 24-bit phase. Saw is the top 12 bits; triangle folds the phase; pulse is full-scale high or low by `PULSE_WIDTH`; noise is a 23-bit LFSR clocked when phase bit 19 rises. Waveform outputs are 12-bit unsigned, centred to signed before the envelope.
- **Envelope.** 8-bit level. Gate 0→1 enters attack (linear up to 255), then decay (towards the sustain level × 17), then holds sustain while the gate is high. Gate 1→0 enters release toward 0. Each of the 16 rate indices is a fixed number of output frames per level step, from about 6 ms to 8 s for a full attack. The table is original and lives in the spec. Decay and release use a simple piecewise-exponential curve (step period doubling below fixed level thresholds) to sound right, with the thresholds in the spec.
- **Filter.** One integer Chamberlin state-variable filter shared by voices with `ROUTE` bit 0. `FILTER_CUTOFF` (11 bits mapped through a fixed table to the coefficient), `FILTER_RESONANCE` (4 bits) and `FILTER_MODE` (low-, band-, high-pass bits, summed when several are set). State is two saturating signed integers in device state. Sample channels can also be routed through the filter (`CONTROL` bit 3), so a MOD channel can be swept.

### Mixer and globals

- Each source produces a signed 16-bit value per frame, scales by its `VOLUME`/256, and splits by `PAN`: left × (255 − pan)/256 and right × pan/256, rounding down at each step. Routed sources skip pan and feed the shared filter, which adds its output equally to both sides.
- The left and right sums are scaled by `MASTER_VOLUME` (0–255, per side), then clamped (saturated) to i16.
- Globals: `MASTER_VOLUME` (left byte, right byte), `SOUND_STATUS` (read: one bit per channel that signalled; write-1-to-clear), `SOUND_IRQ_ENABLE` is the per-channel `CONTROL` bit 2. The filter registers sit with the globals.
- **Reset:** all channels stopped, all voices gated off with level 0, filter state zero, master volume 255/255, accumulator zero, ring empty. Sample RAM is **cleared at cold init and preserved across machine reset**, so a host or kernel can keep loaded samples. (Builder: confirm against how RAM itself is treated at reset in bus memory v2: RAM is preserved by "resetting execution". Match that.)

### Interrupt controller

- PENDING, ENABLE and ACK widen from 5 to 6 bits. Bit 5 is **sound**: an edge-triggered source set on the edge any channel sets its `SOUND_STATUS` bit. `SOUND_STATUS` holds which channel; the handler clears it there and acknowledges bit 5.
- This is an additive change to the v2 controller, specified in mmio v3. ADR 0011 (Phase 5c) adds no peripherals version and no interrupt sources, so mmio v3 and bit 5 are this work's. *(Checked at the builder check.)*

### Version numbers

ABI v7, snapshot v5 and native ISA v3 belong to Phase 5c, which changes the CPU; this work changes only devices. This branch uses **ABI v8, snapshot v6 and peripherals v3** from the start, describing each as "v7/v5 plus the sound changes". Until 5c lands, the files that describe v8 and v6 state their predecessor as the then-current v6/v4 and are rebased onto v7/v5 when 5c merges. Whichever branch merges second renumbers nothing; it only rebases the predecessor links and code. *(My call.)*

### C ABI v8

- `CONS32_DEVICE_BYTES` grows by the sample RAM (2 MiB) and the sound register state; the v1 voice state and mono PCM ring are removed.
- `cons32_audio_read(state, int16_t *frames, capacity)` now returns stereo frames: `frames` holds 2 × capacity interleaved i16, the return value counts frames. `CONS32_SAMPLE_RATE` becomes 44,100 and `CONS32_SAMPLE_CAPACITY` 4,096 frames.
- A read-only inspection entry point lets hosts read channel and voice state for MCP without bus accesses (exact shape is the builder's; it must not change state).
- A host-side `cons32_sample_ram_write(state, address, bytes, length)` lets the monitor preload sample RAM is **not** added: loading is the guest's job, so the same path is tested on every host.

### Snapshot v6

- Format v6 = v5 with device payload v3: the sound registers, accumulator, filter state, envelope and LFSR state, the output ring and the full 2 MiB sample RAM. Restore validates every field range before changing CPU or memory. v5 and older are rejected, as each previous version did.
- Snapshot v6 is written against v5 after Phase 5c lands; until then the branch carries it against v4 and is rebased.

### Hosts

- **Desktop:** opens SDL audio at 44,100 Hz, S16, 2 channels, and fills a 50 ms queue before unpausing playback. The desktop paces frames against cumulative time deadlines and refills the queue after an underrun. A queue exceeding 4,096 frames is cleared before refilling.
- **Monitor:** `--wav FILE` writes a stereo 44.1 kHz WAV of the **whole run**, draining the ring during execution (bounded by a maximum length, for example 60 s, with a clear error past it), instead of only the last 4,096 samples.
- **MCP:** `sound_inspect` returns channel and voice state; `sound_measure` runs N clocks and returns frame count, peak and RMS per side, and the count of non-silent frames, so an agent can check that sound plays and roughly how loud. No samples or files over MCP. These go in their own tool file, given that `mcp/tools.odin` is being split by 5c.

### Guest software

- `compiler/runtime/include/cons32.h` gains the sound register addresses and bit names, usable from C and HolyC32.
- Guest programs in `system/sound/`:
  - **MOD player** in HolyC32: reads a MOD from the disk image via the block controller (layout under "Getting a MOD onto the disk"), parses the 31-instrument ProTracker format (4 or 8 channels by the `M.K.`/`8CHN` tag), uploads samples to sample RAM, sets channel pan to the classic L-R-R-L layout, and runs tracker ticks from deadlines on the kernel’s 10 ms scheduler (50 Hz at the default tempo). Effects: the common ProTracker set (arpeggio, portamento up/down/to note, vibrato, volume slide, sample offset, position jump, pattern break, set volume, set speed/tempo, the most used `E` sub-effects). The exact supported list is in the player's README; unsupported effects are ignored.
  - **Copper Steps** is a standalone `/BIN/COPPER` demo that plays the generated MOD using the same player.
  - **Synth demo** in HolyC32: a short tune on the 8 voices showing waveforms, envelopes, sync/ring and a filter sweep.
- **Test MOD:** an original 4-channel MOD generated at build time by a small host tool from synthesized samples (sine, square, noise drum) and a short pattern. Being generated in-repo, it needs no outside provenance.

### Getting a MOD onto the disk

**Decided by the user: through the kernel.** The MOD player is a program for the Phase 5c kernel. It opens the `.mod` as a file on the FAT-simple disk ([ADR 0011](../../adr/0011-phase5c-kernel.md), `spec/disk/fat-v1.md`) through the kernel's core file interface, and `cons32-disk` packs the generated test MOD (and any `.mod` the user owns) into a disk image. A raw sector layout was considered and rejected: it would be throwaway once the file system exists.

Consequence for ordering: the work splits in two plans. **Plan S1** (hardware, ABI, snapshot, hosts, MCP, register header, a kernel-free synth and sample test program) has no dependency on 5c and can start now, rebasing over 5c as described. **Plan S2** (MOD player, MOD generator, synth demo as kernel programs, and cooperative sound device ownership through the kernel) starts after 5c merges to main.

### Tests

- Component tests (C, `tests/components/`): accumulator frame spacing (362/363) and exact count over 16,000,000 edges; sample RAM port addressing, wrap and ERROR cases; channel one-shot, loop wrap by overshoot, re-latch on end, 8/16-bit point conversion, rate limit; envelope phase transitions and timings from the table; oscillator waveforms and LFSR sequence; sync and ring; filter step against independent fixture values; pan and saturation; status bits and IRQ bit 5 same-edge ordering; reset and validation; retired v1 addresses return ERROR.
- Integration (`tests/integration/`): a native or C program that loads a sample and plays it, checked by monitor WAV output against expected frames; the MOD player on the generated MOD checked for non-silent stereo output and a golden digest of the first N frames; snapshot v6 save/restore replay of an audio run; MCP `sound_inspect`/`sound_measure`.
- `make test-desktop` covers 44.1 kHz stereo queuing with the dummy driver.
- Existing users of the v1 voices (`examples/devices.s32`, `examples/display.s32`, `make play-phase4`, `make demo-phase4`, `tests/components/test_devices.c`) move to the new synth voices.

### Documentation

- ADR 0012 (this decision), amending ADR 0008's audio clause.
- `spec/devices/mmio-v3.md`, `spec/abi/c-odin-v8.md`, `spec/snapshots/format-v6.md`.
- `docs/fpga-and-verification.md`: a sound section (time-multiplexed 16-source mixer per frame, sample RAM in SDRAM, envelope and filter as integer pipelines) and the differential comparison of PCM frames.
- README status.

## Left to the builder

Exact register offsets inside `F005B000–F005BFFF`; the envelope rate table and decay thresholds; the cutoff table and resonance mapping; the exact pan and volume integer formulas (documented in the spec); the inspection ABI shape; where the examples and the MOD generator live and what language the generator is written in (Odin, as host tools are); the list of MOD effects beyond the common set.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
