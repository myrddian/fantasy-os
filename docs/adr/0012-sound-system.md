<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0012 · Sound system: sample channels and SID-style voices

**Status:** Accepted. Implemented in [Plan S1](../superpowers/plans/2026-11-26-sound-hardware.md) and [Plan S2](../superpowers/plans/2026-11-26-sound-software.md). This decision amends [0008](0008-personal-computer-devices.md) and follows the [sound design](../superpowers/specs/2026-11-26-sound-design.md).

## Context

Phase 4 gave CONS-32 eight square-wave voices: whole-Hz frequency, an 8-bit volume, mono output at 32 kHz and a 4,096-sample ring the host drains. That makes bleeps. It cannot play recorded sound, shape a note or place sound in stereo. Games, written in HolyC32 now and in Lisp later, are the main users and need both music and effects.

The owner asked for a mix of two classic designs:

- An Amiga-style sample system, expanded to 16 bits, 44.1 kHz and 8 tracks. It needs enough hardware to play a MOD file, but not every Amiga quirk.
- A sound chip in the spirit of the 80s. The owner chose the SID style: a few waveforms, envelopes and a resonant filter.

The machine must stay reproducible on a MiSTer-class FPGA ([FPGA migration](../fpga-and-verification.md)). The memory bus has one master and no arbitration ([bus memory v2](../../spec/bus/memory-v2.md)).

## Decision

**One sound device** at `F005B000–F005BFFF` (peripherals v3) replaces the v1 voice block, which returns bus ERROR from v3 on. It mixes two kinds of source into stereo 16-bit output at exactly 44,100 frames per 16,000,000 edges. A fractional accumulator spaces frames 362 or 363 edges apart, so the nominal 16 MHz clock is unchanged.

**Sample RAM is private to the device.** It is 2 MiB, which the CPU fills through an address register and an auto-incrementing data port. The owner chose this over DMA from main RAM. DMA would make sound the first second bus master and would make CPU timing depend on how many channels are playing. Private sample RAM keeps the bus, the CPU and the scheduler unchanged, and the cost is a load copy. On an FPGA board the sample RAM is a region of external memory owned by the sound core. Letting the emulator read RAM for free was rejected, because no hardware can do that.

**Eight sample channels.** Each plays 8-bit or 16-bit signed points from sample RAM. Each has a start, a length, an optional loop, a 16.16 fixed-point rate, an 8-bit volume and pan, and an interrupt at each end event.
- Sample registers written while a channel plays take effect at its next end. This is the useful part of Paula's double buffering.
- Playback uses the nearest point, with no interpolation.
- The hardware has no tracker effects. A player program produces them by changing rate and volume.

**Eight SID-style voices.** Each has a 24-bit phase accumulator; triangle, saw, variable-width pulse and noise waveforms; and an ADSR envelope with a gate. Hard sync and ring modulation work against the previous voice.
- One integer state-variable filter (low-, band- and high-pass) is shared by any voice or channel routed through it.
- Voices expose their envelope and oscillator levels read-only, for game modulation.
- There are no combined waveforms, no analog filter curves and no envelope bugs.

**Mixing.** Each source is scaled by its volume and split by pan. The two sides are scaled by a master volume and saturated to i16.

**The interrupt controller gains source bit 5, sound.** It is set on the edge a channel signals an end event. PENDING, ENABLE and ACK widen from 5 to 6 bits.

**Versions.**

| Item | Version | What changes |
| --- | --- | --- |
| C ABI | v8 | Device layout and stereo `cons32_audio_read`, at 44,100 Hz with 4,096 frames |
| Snapshot format | v6 | Device payload v3, including the full sample RAM |
| Peripherals | v3 | The sound device |

Phase 5c owns ABI v7, snapshot v5 and native ISA v3 ([0011](0011-phase5c-kernel.md)). It changes the CPU, and this work changes only devices. The two are rebased onto each other in merge order.

**Hosts.**
- The desktop plays stereo audio at 44.1 kHz.
- The monitor's `--wav` records a whole run.
- MCP gains `sound_inspect` and `sound_measure`, so agents can check sound without receiving audio data.

**Software.** The MOD player and the synth demo are HolyC32 programs for the Phase 5c kernel. The player loads `.mod` files from its FAT-simple file system and drives tracker ticks using cumulative deadlines on the kernel’s 10 ms scheduler. The kernel clears playback, synth gates and filter routing to the output when the task holding the sound claim ends. Both programs and an original generated MOD ship on the system disk.

## Consequences

- Games get Amiga-class sample playback and a SID-class synth with no CPU cost per sample. The sample RAM costs 2 MiB of device state and snapshot size, and loading samples takes about a quarter of a second for a 500 KB MOD.
- The v1 voice programs (`examples/devices.s32`, `examples/display.s32`) and their tests move to the new device. v5 and older snapshots cannot be restored.
- The FPGA core time-multiplexes 16 sources over about 362 clocks per frame, using integer multiply-accumulate and one small filter pipeline. It needs a sample RAM port with a bounded latency of at most 8 reads per frame.
- A later general DMA engine would need its own ADR. This decision neither requires one nor rules one out.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
