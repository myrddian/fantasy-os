<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v3

Peripherals v3 extends [v2](mmio-v2.md) with the sound device from [ADR 0012](../../docs/adr/0012-sound-system.md) and a sixth interrupt source. The eight v1 audio voices at `F0053000–F005303F` are retired and every access to that range returns bus ERROR. Other v2 devices retain their register and timing contracts.

The bus evaluates the request, then advances the CPU, then ticks the devices. A register or sample RAM write completed on edge e is visible to the sound engine on that edge. All sound registers require aligned full-word accesses. An unassigned offset, write to a read-only register or out-of-range write returns ERROR and changes nothing.

## Sound register map

Sound occupies `F005B000–F005BFFF`. Offsets below are hexadecimal byte offsets relative to the base.

| Offset | Register | Access | Meaning |
| --- | --- | --- | --- |
| `000` | SRAM_ADDR | R/W | Word-aligned byte address in `000000–1FFFFC` |
| `004` | SRAM_DATA | R/W | Little-endian word at SRAM_ADDR. Each successful access advances the address by four, wrapping at `200000` |
| `008` | MASTER_VOLUME | R/W | Left in bits 7:0, right in bits 15:8. Upper bits are ignored on writes and read as zero |
| `00C` | STATUS | R/W1C | Sticky per-channel end bits 7:0. Writes clear the selected bits and ignore upper bits |
| `010` | FILTER_CUTOFF | R/W | 0–2047 |
| `014` | FILTER_RESONANCE | R/W | 0–15 |
| `018` | FILTER_MODE | R/W | 0–7. Bits 0, 1 and 2 select low-, band- and high-pass respectively |
| `100 + 40n` | Channel n | | n = 0–7 |
| `400 + 40n` | Voice n | | n = 0–7 |

Sample RAM holds 2,097,152 bytes and is accessed by the CPU only through this port. Cold initialization zeros it. Machine reset preserves sample RAM and resets the sound registers and internal state, including the SRAM port address, output ring and accumulator. MASTER_VOLUME resets to `FFFF`, each voice noise LFSR to `7FFFFF`, and other sound state to zero.

## Sample channels

| Channel offset | Register | Access | Meaning |
| --- | --- | --- | --- |
| `00` | START | R/W | Sample byte address, 0–`1FFFFF` |
| `04` | LENGTH | R/W | Length in points, 0–`200000` |
| `08` | LOOP_START | R/W | Loop start relative to START in points, 0–`200000` |
| `0C` | LOOP_LENGTH | R/W | 0 (one-shot), or 8–`200000` points |
| `10` | RATE | R/W | Unsigned 16.16 points per frame, 0–`00080000` |
| `14` | VOLUME | R/W | 0–255 |
| `18` | PAN | R/W | 0 left, 255 right |
| `1C` | CONTROL | R/W | Bit 0 play, bit 1 16-bit format, bit 2 end IRQ, bit 3 route to filter. Other bits must be zero |
| `20` | POSITION | R | Integer playback point |

START through LOOP_LENGTH have active and pending copies. Reads return the pending copy. While stopped, writes set both copies. While playing, writes update the pending set and mark it dirty. A CONTROL write with play set validates and latches the pending set, clears its dirty flag and restarts at position zero. A CONTROL write with play clear stops the channel, keeps its position and fraction, and keeps the staged register values for the next start. A set can latch only if its byte extent fits in sample RAM, 16-bit format has an even START, and a nonzero loop length does not extend past LENGTH. Starting a zero-length sample leaves play clear and generates no end event.

For each playing channel a frame reads one point at the integer part of its 32.16 position and advances by RATE. The mixer uses signed 8-bit points multiplied by 256 or signed little-endian 16-bit points. A non-looping sample ends at LENGTH. A looping sample ends at LOOP_START + LOOP_LENGTH, including on the first pass.

Reaching the end signals one end event for that frame. A valid dirty set replaces the active set and starts with the overshoot relative to point zero. If that position exhausts a short or empty replacement one-shot, play clears and POSITION is the replacement's LENGTH. A replacement with a loop always contains the overshoot because the minimum loop length is eight and the overshoot is less than eight. If the dirty set is invalid, the pending copy reverts to the active set. Without a replacement, a loop wraps to LOOP_START plus the overshoot modulo LOOP_LENGTH, including the fractional part. A one-shot clears play and leaves POSITION at LENGTH. VOLUME, PAN and RATE apply on the next mixed frame, independent of the sample latch.

If bit 2 of CONTROL is set at the end event, the channel sets its STATUS bit and raises interrupt source 5. Set STATUS bits remain sticky. Further enabled end events raise source 5 even when the STATUS bit is already set.

## Synth voices

| Voice offset | Register | Access | Meaning |
| --- | --- | --- | --- |
| `00` | FREQ | R/W | 24-bit phase increment. Frequency is `FREQ × 44100 / 2^24` Hz |
| `04` | PULSE_WIDTH | R/W | 0–`FFF` |
| `08` | CONTROL | R/W | Bits 0–3 gate, sync, ring and test. Bits 4–7 select triangle, saw, pulse and noise. Upper bits must be zero |
| `0C` | ATTACK_DECAY | R/W | Attack index in bits 7:4, decay in 3:0 |
| `10` | SUSTAIN_RELEASE | R/W | Sustain index in bits 7:4, release in 3:0 |
| `14` | VOLUME | R/W | 0–255 |
| `18` | PAN | R/W | 0 left, 255 right |
| `1C` | ROUTE | R/W | 0 dry, 1 route to filter |
| `20` | ENV | R | Current envelope level, 0–255 |
| `24` | OSC | R | Top eight bits of the most recent 12-bit waveform |

Each frame first advances all phases by FREQ modulo `2^24`. Test holds a voice's phase at zero and reseeds its LFSR. For hard sync, reset a synced voice's phase when the previous voice's unsynced phase bit 23 rose on this frame. The previous voice of voice 0 is voice 7. All sync decisions use the same pre-sync transitions. The noise shift uses the rising edge of bit 19 before sync. Its 23-bit LFSR shifts left with bit 22 XOR bit 17 as feedback into bit 0.

| Waveform | 12-bit value w |
| --- | --- |
| Triangle | `((phase >> 11) & FFF) XOR (fold ? FFF : 0)` with `fold` equal to phase bit 23, XORed with the previous voice's final bit 23 when ring modulation is set |
| Saw | `phase >> 12` |
| Pulse | `FFF` when `phase >> 12` is at least PULSE_WIDTH, otherwise zero |
| Noise | The top 12 bits of the LFSR |

Exactly one waveform bit must be set for audio. Zero or multiple bits produces silence and makes OSC zero. Each selected waveform's signed output is `asr((w − 2048) × 16 × ENV, 8)`.

The envelope level starts at zero. A gate rise enters attack from the current level, and a gate fall enters release. On attack, the level increases to 255 and enters decay. Decay lowers it toward `sustain × 17`, after which it holds while gated. Release lowers the level to zero. Each step takes the following base number of frames for its rate index, starting at index 0.

```text
1, 2, 3, 5, 8, 12, 17, 24, 34, 48, 68, 96, 136, 272, 692, 1384
```

For decay and release, multiply the base period by 1 for a level above 128, 2 above 64, 4 above 32, 8 above 16, 16 above 8, and 32 otherwise. The multiplier uses the level before the step. The mixer uses the envelope level after this frame's step.

A gate transition resets the step counter. A gate rise at level 255 enters decay directly. A write that changes the current step period restarts its counter. Lowering the sustain target below the held level resumes decay. Raising it above the current level ends decay and holds the current level.

## Frame clock, mixer and output

The accumulator adds 44,100 per tick. If it reaches 16,000,000, subtract 16,000,000 and emit one frame. The first frame is on edge 363 after reset. Frame gaps are 362 or 363 edges, and 16,000,000 ticks produce exactly 44,100 frames.

In every mixer formula `asr(a, b)` means floor division of signed a by `2^b`. Each source produces `s = asr(value × VOLUME, 8)`. Dry sources add `asr(s × (255 − PAN), 8)` to the left sum and `asr(s × PAN, 8)` to the right. Routed sources instead add s to the shared filter input x. The integer state-variable filter computes:

```text
f = 64 + 32 × FILTER_CUTOFF
q = 65536 − 3840 × FILTER_RESONANCE
low = sat20(low + asr(f × band, 16))
high = x − low − asr(q × band, 16)
band = sat20(band + asr(f × high, 16))
```

`sat20` clamps to the inclusive range `−1048576…1048576`. Sum the selected mode terms, clamp the result to signed 16-bit and add it equally to both sides. Each side then outputs `clamp_i16(asr(sum × MASTER_VOLUME_side, 8))`. The 4,096-frame output ring stores interleaved signed 16-bit left and right values. When full, the next frame replaces the oldest.

## Sound interrupt

IRQ PENDING, ENABLE and ACK at `F005A000`, `F005A004` and `F005A008` operate as in [v2](mmio-v2.md#interrupt-controller) and cover bits 5:0. Bits 31:6 read as zero or are ignored on writes. Bit 5 is set by a sound end event with the channel IRQ enabled. If the guest acknowledges bit 5 on the same edge as an event, the later device tick sets it again. STATUS and PENDING are independent. An IRQ raised on edge e reaches the CPU on edge e + 1.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
