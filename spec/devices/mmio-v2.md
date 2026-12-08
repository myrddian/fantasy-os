<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v2

Peripherals v2 is [v1](mmio-v1.md) plus text mode, an interrupt controller, character input events, and an 8 MiB block medium. Everything not listed here keeps its v1 behavior. This includes the 2-edge access rule, the byte lanes of buffer windows, the full-word rule and ERROR for reserved addresses and wrong directions, the order "evaluate the request, advance the CPU, tick the devices", the video framebuffer and palette, audio, timers, mailbox registers and reset rules. Addresses lie in `F0000000–F005FFFF` of [bus memory v2](../bus/memory-v2.md). It formalizes [ADR 0010](../../docs/adr/0010-phase5a-platform-and-compiler.md).

## Device map additions

| Address | Size | Access | Contents |
| --- | --- | --- | --- |
| `F0056000` | word | Read/write | MODE |
| `F0056004` | word | Read/write | CURSOR |
| `F0056008` | word | Read/write | CURSOR_STYLE |
| `F0057000–F00582BF` | 4,800 bytes | Read/write | Text RAM, 80 × 30 cells |
| `F0059000–F0059FFF` | 4,096 bytes | Read/write | Font RAM, 256 glyphs × 16 rows |
| `F005A000` | word | Read | IRQ PENDING |
| `F005A004` | word | Read/write | IRQ ENABLE |
| `F005A008` | word | Write | IRQ ACK |

Addresses that name no register or byte (`F005600C–F0056FFF`, `F00582C0–F0058FFF`, `F005A00C–F005AFFF`) return bus ERROR. The text and font windows support the four byte lanes like RAM. Registers require an aligned full-word access.

## Text mode

The text plane is a grid of 80 columns and 30 rows. Each cell is an 8 × 16 pixel glyph, so the grid fills 640 × 480. Cell (x, y), with x in 0–79 and y in 0–29, covers pixels 8x to 8x + 7 and 16y to 16y + 15.

**MODE** takes 0 for the framebuffer alone, 1 for text and 2 for text over the framebuffer. A write of any other value returns bus ERROR and changes nothing. Reset value is 0. MODE changes only what the presentation pass shows: text RAM, font RAM and the cursor registers stay readable and writable in every mode.

**Cells.** The cell for (x, y) is at text RAM offset `2 × (80y + x)`. The first byte is the character, an index into font RAM that follows code page 437. The second is the attribute: bits 3:0 select the foreground palette index and bits 7:4 the background palette index, both from palette entries 0–15.

**Font RAM.** Glyph g, row r (0–15) is the byte at `F0059000 + 16g + r`. Bit 7 is the leftmost pixel and bit 0 the rightmost. A set bit is a foreground pixel.

**CURSOR.** X is bits 7:0 and Y bits 15:8. Writes keep bits 15:0 and ignore bits 31:16, which read as zero. A cursor outside the grid (x ≥ 80 or y ≥ 30) is not displayed.

**CURSOR_STYLE.** Bit 0 is visible, bit 1 is blink, bits 11:8 are the first scanline and bits 15:12 the last scanline, each of 0–15. Writes keep bits 15:0 in those fields and ignore other bits, which read as zero. If the last scanline is below the first, nothing is drawn.

**Presentation.** The host composes the plane, and the guest never draws glyphs.

- Mode 0 shows the framebuffer only.
- Mode 1 draws every cell: a set glyph pixel takes the foreground palette color and a clear pixel the background color.
- Mode 2 draws the framebuffer, then draws only the set glyph pixels in each cell's foreground color. The background nibble is ignored in mode 2.
- A visible cursor inverts nothing. It fills the cell rows from the first through last scanline, all 8 pixels wide, in the foreground color of the cell it sits on. In modes 1 and 2 only.
- Blink phase belongs to the presentation and is not guest-visible. The monitor's text and image exports treat a blinking visible cursor as shown.

**Reset values.** A machine reset sets MODE 0, CURSOR 0, and CURSOR_STYLE `0xFE03`: visible, blinking, scanlines 14 to 15. It fills text RAM with the pairs `20 07` (space, light gray on black) and loads the boot font into font RAM. The boot font is the CP437 glyph set (for now only codes 0x01, 0x20–0x7E and 0xB0–0xDF have glyphs; other codes are placeholder boxes), drawn originally in this repository, and glyph 0x20 is all zero. Palette entries 0–15 keep the boot palette until written.

## Interrupt controller

Registers are 5 bits wide. Source bits:

| Bit | Source | Event that sets PENDING |
| --- | --- | --- |
| 0 | Timer 0 | The edge on which the timer's expiry bit is set |
| 1 | Timer 1 | The same, for timer 1 |
| 2 | Input FIFO not empty | Level: every device tick that finds at least one queued event |
| 3 | Disk transfer complete | The edge on which the disk status becomes 2 (complete) or 3 (invalid LBA) |
| 4 | Inbound mailbox full | Level: every device tick that finds the host-to-guest slot full |

- **PENDING** (`F005A000`, read) holds one sticky bit per source. A source sets its bit in that device's tick, after the CPU of the same edge. The bit stays set until acknowledged. PENDING is latched whether or not the source is enabled, so a guest may poll it. Bits 31:5 read zero. A write returns bus ERROR.
- **ENABLE** (`F005A004`, read/write) selects the sources that drive the CPU line. Bits 4:0 are stored. Bits 31:5 are ignored on write and read zero. Reset value 0.
- **ACK** (`F005A008`, write) clears each PENDING bit whose written bit is 1. Bits 31:5 are ignored. A read returns bus ERROR.
- **Same-edge ordering.** A register write is visible to that edge's tick. An ACK write that clears a bit on edge e, together with an event for the same source on edge e, leaves the bit set. For the level sources this means ACK while the FIFO is still non-empty, or the inbound mailbox still full, does not stick: the bit sets again in the same edge's tick. A handler pops the FIFO or reads the mailbox until empty and then acknowledges.
- **The CPU line.** The level is `(PENDING & ENABLE) != 0`. Odin computes it after each edge's device tick and delivers it to the CPU before the next edge with `cons32_cpu_set_irq`. A source raised on edge e is visible to the CPU on edge e + 1. A guest read on edge e of PENDING returns the state before that edge's updates. Clearing ENABLE or acknowledging on edge e lowers the level seen on edge e + 1, so the CPU may still take an interrupt on edge e that was raised earlier.
- PENDING and the timers' own sticky expiry bits are independent. A timer configuration write or an acknowledge of the timer's own bit does not touch PENDING, and ACK does not touch a timer's own bit. Reset clears PENDING and ENABLE.

## Character input events

The input FIFO of v1 gains one event type. The 32-event capacity, dropping and the register meanings are unchanged.

| Type | Low 24 bits |
| --- | --- |
| 7 · Character | Unicode code point in bits 20:0, bits 23:21 zero |

Keyboard scancode events (type 1) remain and are independent. The desktop forwards SDL text input as type 7 events. SDL text input carries no control characters, so a press of Return or keypad Enter also queues a type 7 U+000A, a press of Backspace a type 7 U+0008, and Ctrl-C a type 7 U+0003, after the key's type 1 event. A program that reads text reads only type 7 events and sees each of those keys once. A host rejects a code point above `10FFFF` and a surrogate range value `D800–DFFF`. Control characters (such as U+000A and U+0008) are carried as code points and not mapped to glyphs. The character-to-cell mapping for display uses code page 437: code points that have a CP437 byte map to that byte, and all others map to `?` (0x3F). The MCP `console_type` queues the code points of its string unchanged, as the desktop does for SDL text input, so a type 7 event carries a Unicode code point from every host, and mapping to CP437 for display is the guest's job. The text is valid UTF-8 from JSON, so no surrogate or value above `10FFFF` is queued. `console_read` maps cell bytes to Unicode by the table, shows a NUL cell as a space and trims trailing spaces from each line. The monitor's `--text` export uses the same table and trimming.

## Block medium

The medium has 16,384 sectors of 512 bytes, a capacity of 8 MiB. Valid LBA is 0–16,383. The registers, the buffer window, command encodings, the 32-edge transfer time and the status values are those of v1, and an LBA of 16,384 or more gives status 3. The disk raises IRQ source 3 on the edge that status becomes 2 or 3.

## Snapshots

[Snapshot format v5](../snapshots/format-v5.md) stores the device state of this version. It is unchanged from [format v4](../snapshots/format-v4.md).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
