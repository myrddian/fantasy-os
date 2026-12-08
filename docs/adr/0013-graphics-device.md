<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0013 · Mixed-mode graphics: 1024 × 768 raster and a tile and sprite scene engine

**Status:** Proposed. The reference model and simulator implement the [graphics design](../superpowers/specs/2026-11-26-graphics-design.md) under [Plan G1](../superpowers/plans/2026-11-26-graphics-device.md). Formal acceptance awaits the owner. The decision proposes amendments to [0008](0008-personal-computer-devices.md) and [0010](0010-phase5a-platform-and-compiler.md).

## Context

CONS-32 shows one 640 × 480 indexed framebuffer and an 80 × 30 text plane. The CPU draws every pixel at about 31 clocks per word, so moving scenery and large animated objects cost a whole frame's budget. The owner wants three things: a larger desktop; a game engine in the spirit of the Game Boy Advance, with tiles, two backgrounds (one affine) and sprites up to 512 × 512 with affine transforms; and a way to run a game in a window of that desktop. The model must stay deterministic and reproducible on a MiSTer-class FPGA, and the bus keeps one master.

## Decision

**Two raster modes.**
- The legacy 640 × 480 framebuffer keeps its address and timing.
- A 1024 × 768 framebuffer lives in a new graphics window, `F0100000–F02FFFFF`, defined by bus memory v3. The window has one wait edge, because any board places this memory in SDRAM.
- RASTER selects which framebuffer is shown. The text plane is shown only at 640 × 480.

**A scene engine with private VRAM.**
- The CPU writes tiles, maps, a sprite table and a scene palette through the graphics window.
- The device reads them without bus traffic, as the sound device reads its sample RAM ([0012](0012-sound-system.md)), so the CPU bus and its timing are untouched.
- Tiles are 8 × 8 at 4 bits per pixel, with 16 palette banks and index 0 transparent.
- There are two backgrounds, and BG1 may be affine. There are 128 sprites of up to 64 × 64 tiles with an optional 16.16 affine matrix.
- The register layout and formats are original.

**Submit, busy, ready, publish.**
- The guest submits a scene. The device renders it into the back buffer and stays busy for D = 512 + ⌈B / 8⌉ + ⌈S / 4⌉ edges, where B is background samples and S is accepted sprite samples. While busy, tile and map RAM refuse writes with bus ERROR, as the disk sector buffer does.
- The result is published at the first virtual vertical blank (60 per 16,000,000 edges) at which it is ready.
- The model renders atomically at submit. The hardware renders progressively from the same frozen inputs, with the sprite table and registers latched at submit. The two agree by construction, and a snapshot never holds a partial render.
- Scanline renderers with live VRAM were rejected. Their output depends on write timing within the frame, which the model would have to simulate per line.

**A fixed sprite budget with a whole-sprite drop rule.**
- A render accepts sprites in index order while their clipped box areas total at most 393,216 samples. The first sprite that would exceed the budget, and every enabled sprite after it, are dropped and reported.
- Background work is bounded by construction at 2 × 640 × 480 samples.

**One composition path in C.** `cons32_video_compose` builds the presented RGB image from the raster framebuffer, the keyed and clipped scene window at 1× or 2× scale, and the text plane. The Odin text drawing moves into C. SDL and the headless export call the same function, so they cannot diverge.

**Frame-coherent presentation.** The presentation registers, the key and the scene palette are latched at each vertical blank. Legacy raster, palette and text state still take effect at once.

**Interrupt source 6** is vertical blank. The IRQ registers widen to 7 bits.

**Versions.**

| Item | Version | What changes |
| --- | --- | --- |
| Bus memory | v3 | The graphics window `F0100000–F02FFFFF` with 1 wait edge |
| Peripherals | v4 | RASTER, the scene engine, the video registers at `F005C000` and IRQ source 6 |
| C ABI | v9 | Device layout, `cons32_video_bus`, `cons32_video_compose` and `cons32_video_peek` |
| Snapshot format | v7 | Device payload v4 with a 1,739,008-byte graphics block |

## Consequences

- Games get layered, scrolling, rotating scenes without CPU drawing. A render takes at most 66 % of a frame of device time and no CPU time. Tile and map updates must be made while the device is idle, as GBA games update during vertical blank.
- A guest that writes all ones to IRQ ENABLE now also enables vertical blank. No program in this repository does that. The device test that writes `FFFFFFE5` changes its expected value to `65`.
- Device state grows by 1.66 MiB and snapshots by the same amount. Existing v6 snapshots cannot be restored.
- Hosts must handle two output sizes. The monitor's frame export follows RASTER.
- The FPGA core needs about 2 MB of SDRAM for graphics, BRAM for the sprite table, palettes, line buffers and a tile cache, a pre-pass for sprite cost and a line renderer. Throughput and wait states remain to be measured.
- Raster effects, blending, a blitter and DMA would each need their own ADR. This decision neither requires them nor rules them out.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
