<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0017 · Copper lists and a graphics-memory Blitter

**Status:** Proposed. The owner chose Copper plus Blitter and approved explicit vertical-blank
page flips. Formal acceptance of this record is pending.

## Context

CONS-32 has indexed rasters, an affine scene engine and a single C compositor. The scene renderer
freezes its inputs at SUBMIT and publishes completed scenes at vertical blank. Adding a live beam
to that contract would make common effects depend on the guest's write position within a physical
frame. Drawing a wide bitmap with the CPU costs about 31 edges per word.
[ADR 0013](0013-graphics-device.md)

The baseline is upstream `6d68a71`, which includes desktop MCP attachment. The machine continues
to use one system bus master. A peripheral can operate in its own memory, as sound already does.
[ADR 0012](0012-sound-system.md)

## Decision

- Two independent Copper lists address scene rows and raster rows. Scene Copper latches at
  SUBMIT. Display Copper latches at vertical blank. Each has two memory banks and a small register
  allowlist. A malformed list selects base settings for the entire render or frame.
- The Blitter copies, fills and performs colour-key copies in graphics memory. A single operation
  runs for a fixed number of edges based on the resolved rows and memory transfers. Active
  rendering and active blitting serialize. Working arguments can change while admitted operands
  remain locked. Polling reports completion and refused starts.
- Each raster has an opt-in buffered mode with an explicit vertical-blank page flip. The guest
  draws into the hidden page and can issue several blits before sealing that page for publication.
  Exiting buffered mode exposes the original direct framebuffer.
- Snapshots encode frozen inputs, completed hidden results and edge counters. They can be taken
  between any two edges. All hosts use `cons32_video_compose` for RGB and the same side-effect-free
  machine procedures for inspection.
- Cooperative kernel ownership restores the display settings on task exit, kill or trap. Cleanup
  cancels pending flips and schedules both display Copper disable and direct raster routing.
  Admitted operations retire on their original schedule.

| Item | Version | Change |
| --- | --- | --- |
| Bus memory | [v4](../../spec/bus/memory-v4.md) | Copper banks, scratch region and framebuffer routing |
| Peripherals | [v5](../../spec/devices/mmio-v5.md) | Copper, raster mode and flip controls, Blitter |
| C/Odin ABI | [v10](../../spec/abi/c-odin-v10.md) | Canonical device size and peek coverage |
| Snapshot | [v8](../../spec/snapshots/format-v8.md) | Canonical device payload v5 |

## Consequences

The new device state adds 2,483,328 bytes. Private pages remove the need for a full-frame copy at
vertical blank. An explicit flip can wait more than one frame for a long blit. The kernel and the
Blitter preserve the seven IRQ sources. Programs that use both engines must poll the busy bits
before submitting work or accessing locked graphics memory.

The design reserves external memory service for the Blitter and uses BRAM for Copper and palette
state. The reference backend verifies clock and pixel behavior. The target board still needs
contention and timing closure measurements. [Technical design](../superpowers/specs/2026-11-27-copper-blitter-design.md)

Hardware line and polygon commands, blending, alpha, mosaic, scene windows, 8-bit tiles, and Copper
commands that start blits remain separate decisions.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
