<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v1

The audio block described here is retired by [peripherals v3](mmio-v3.md).

Guest addresses are byte addresses. Aligned accesses acknowledge on the first response edge, so a device access takes 2 edges: one to issue and latch the request and one for READY. A RAM access takes 3. Buffer windows support the same four byte lanes as RAM. Registers require an aligned full-word access. Reserved addresses, wrong directions and invalid register values return bus ERROR unless a device status is specified below.

Each active CPU edge evaluates the current bus request, advances the CPU, then ticks the devices. Reads see device state before that edge's timer, audio and disk updates. A register write is visible to those updates on the same edge. A halted or faulted CPU advances no further device clocks. Host injection and consumption occur between edges. Machine reset clears the volatile devices and restores the default palette, while preserving the block medium, RAM and ROM.

## Video

| Address | Size | Access |
| --- | --- | --- |
| `F0000000–F004AFFF` | 307,200 bytes | Row-major 640 × 480 framebuffer, one palette index per byte |
| `F0050000–F00503FF` | 1,024 bytes | 256 little-endian words with RGB in bits 23:0 and the high byte ignored |

The boot palette scales RGB332 components to eight bits by integer division. A host presentation pass resolves indices through the palette. The desktop displays the framebuffer in a resizable window, while the monitor exports PPM RGB bytes.

## Input FIFO

| Register | Access | Meaning |
| --- | --- | --- |
| `F0051000` | Read | Number of queued events, 0–32 |
| `F0051004` | Read | Pop the oldest event. Reads return zero when empty |
| `F0051008` | Read | Saturating count of events dropped when the queue was full |

The top byte identifies the event. The desktop uses SDL scancodes and controller enums. A host may enqueue the same binary words through MCP. Read the count to distinguish a queued zero word from an empty FIFO.

| Type | Low 24 bits |
| --- | --- |
| 1 · Keyboard | Scancode in bits 15:0, pressed bit 16 |
| 2 · Pointer movement | X in bits 9:0 and Y in bits 19:10, in guest screen coordinates |
| 3 · Pointer button | Button number in bits 7:0, pressed bit 16 |
| 4 · Controller button | Button in bits 7:0, pressed bit 16, controller slot in bits 23:20 |
| 5 · Controller axis | Signed i16 sample in bits 15:0, axis in bits 19:16, controller slot in bits 23:20 |
| 6 · Controller presence | Attached bit 0, controller slot in bits 23:20 |

## Timers

Timer zero starts at `F0052000` and timer one at `F0052010`.

| Offset | Access | Meaning |
| --- | --- | --- |
| 0 | Read/write | Period in CPU edges. A write replaces the period and resets the countdown and pending bit. Zero disables |
| 4 | Read | Remaining countdown |
| 8 | Read/write | Sticky expiry bit. Any write acknowledges it |

An expiry reloads the countdown from the period. The configuration edge is included as the first countdown edge. The guest polls the pending bit.

## Audio

Voice n starts at `F0053000 + 8n` for n from 0 to 7. Offset 0 sets the frequency in Hz, 0–16,000. Zero mutes the oscillator and freezes its phase. Offset 4 sets volume, 0–255. Both words are readable. A voice changes phase by its frequency each sampled tick, modulo 32,000. The two halves of the phase range select positive and negative volume. The signed sum of eight voices is multiplied by 16 and submitted as mono i16 PCM.

The mixer produces one sample every 500 active CPU edges, equivalent to 32 kHz at the nominal 16 MHz clock. The ring holds 4,096 samples. A full ring drops the oldest sample. Host playback or export drains samples in order.

## Block medium

The medium has 256 sectors of 512 bytes, for a capacity of 128 KiB. The host optionally loads a sector-aligned image at startup. Export writes the full medium. Guest block commands access only this medium.

| Address | Access | Meaning |
| --- | --- | --- |
| `F0054000–F00541FF` | Read/write | One sector buffer. Bus ERROR while busy |
| `F0054200` | Read/write | LBA. A write while busy returns bus ERROR |
| `F0054204` | Read | 0 idle, 1 busy, 2 complete, 3 invalid LBA |
| `F0054208` | Write | 0 acknowledge, 1 read sector, 2 write sector. Bus ERROR while busy |

A valid transfer commits all 512 bytes on the 32nd active edge, counting the command write edge. Invalid LBA sets status 3 and leaves the buffer and medium intact. A reset cancels any pending transfer and clears the buffer. For a write, the guest fills the buffer, sets LBA, issues command 2 and polls status before reuse.

## Binary mailbox

| Register | Access | Meaning |
| --- | --- | --- |
| `F0055000` | Read | Bit 0 marks host-to-guest data ready. Bit 1 marks guest-to-host data ready |
| `F0055004` | Read | Consume the host-to-guest word, or return zero when empty |
| `F0055008` | Write | Submit the guest-to-host word. Bus ERROR when that slot is already full |

Each direction carries one independent unsigned little-endian 32-bit word at a time. A receiver checks the ready flag to distinguish zero from empty. Payload meanings are application-defined. MCP transfers words through this register protocol. Host file I/O is available only through the monitor's explicit image import and export options.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
