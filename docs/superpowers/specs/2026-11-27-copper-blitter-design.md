<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Copper and Blitter design

**Date:** 2026-11-27 · **Status:** Proposed · **Decision:** [ADR 0017](../../adr/0017-copper-blitter.md)

## Scope

Copper lists add rainbow skies, split screens, per-row scroll and affine floor effects. The
Blitter accelerates framebuffer, tile and map work and gives the guest a fast fill path for
rotating vector objects and larger bitmap objects. Explicit raster page flips let the guest
group its blits and CPU drawing into one frame. A graphics demo on the system disk exercises
both Copper domains and the Blitter.

The extension follows the mixed-mode graphics device and the private-memory decision for sound.
Its register values, address ranges and byte layout live in the versioned specifications.
[Graphics design](2026-11-26-graphics-design.md) · [Sound decision](../../adr/0012-sound-system.md) · [Peripherals v5](../../../spec/devices/mmio-v5.md) · [Bus v4](../../../spec/bus/memory-v4.md)

## Raster effects

The scene and display lists act at different points. Scene Copper controls sampling for a
submitted scene. A row can change BG0 or BG1 scroll, the BG1 transform and the backdrop.
The list cannot affect sprite cost or turn on layers, so the original sample accounting still
applies. A per-line overlay is local to the renderer. A caller's later edits to ordinary working
registers apply to a later SUBMIT.

Display Copper controls RGB lookup and scene placement by raster row. It begins with
vertical-blank copies of presentation registers and both palettes. Its palette moves change
selected entries from their row onward. Text uses the ordinary working palette, and the display
key still compares the underlying raster index. For example, placing a 2× scene at Y = 3 means
scene row 0 supplies raster rows 3 and 4. Display Copper can set a different scene palette entry
on row 4 while the same scene indices are sampled on both rows. The C compositor resolves the
result for both monitor and desktop.

Each Copper domain has two eight-kibibyte banks. The CPU builds the next list in the non-active
bank, then writes the selector. The accepted SUBMIT or vertical blank changes the effective
bank and protects it for its lifetime. A same-edge bus write to a newly selected bank is visible
at the latch. The old active bank's lock applies to the bus transaction on that edge. Lists have
one END, sorted rows and up to eight writes per row. The first validation error disables the
entire list and exposes its index through a side-effect-free status register.

## Blitter and publication

The Blitter has one command slot and operates on device-owned byte surfaces. A START either
admits a fully resolved rectangle or records a rejection reason. The command register and
arguments are on the peripheral bus. The transfer itself uses graphics memory ports and adds no
system bus master. It cannot reach main RAM. Every admitted operation has a workload-derived
duration. Colour-key transparency changes destination bytes but consumes the same time as copy.

A raw operand uses a base address and a positive stride. A framebuffer operand uses its mapped
base and signed X/Y. The common clipping interval keeps both operands aligned when a framebuffer
edge removes rows or columns. Within one physical surface, equal-stride overlapping copies use
address order to preserve the original source bytes. Unequal-stride transfers with intersecting
bounding intervals are refused. Separate surfaces and disjoint intervals admit either stride.

While a blit runs, CPU writes to the source and any CPU access to the destination are refused.
An active operation keeps its captured surface IDs through a raster-mode change. There is no
main-memory DMA, independent guest scheduling, or completion IRQ. Concurrent graphics work uses
the same frame schedule with only one active memory-intensive engine. The renderer may wait in
ready state for publication while a blit runs.

Raster mode is opt-in per resolution. A private front page and draw page are separate from the
direct framebuffer. The mapped raster window accesses the draw page while the mode is active.
Composition accesses the front page. RASTER_FLIP seals the draw page, and vertical blank swaps
page indices after the Blitter has retired. A sealed page remains readable subject to the Blitter
destination lock. An admitted flip canceled during cleanup cannot publish, even if the Blitter
retires during that edge. The other page becomes available as the new draw page after a flip.
Private front indices survive mode toggles. If a blit to draw page 0 is still running after
disable and re-enable, scanout returns to private page 1. Direct writes work as before outside
buffered mode.

The C reference model can apply the complete transfer to the hidden destination at START.
An FPGA works progressively while the same locks protect all intermediate values. At the first
bus edge observing unlocked state, the two see identical bytes. Snapshot v8 stores the same
completed data and the original countdown. A restored machine can continue through the exact
publication edge, even if a buffered-mode change moved the mapped window to a different surface.
[Snapshot v8](../../../spec/snapshots/format-v8.md) · [C/Odin ABI v10](../../../spec/abi/c-odin-v10.md)

## Kernel and host interfaces

`GraphicsAcquire()` follows `SoundAcquire()` as a cooperative kernel claim. Return 0 for
a new or repeated claim by the same task, -6 while another task holds it, and -4 from the idle
task. On initial acquisition save the working MODE, RASTER, PRESENT_CONTROL, PRESENT_ORIGIN,
PRESENT_CLIP_ORIGIN, PRESENT_CLIP_SIZE and PRESENT_KEY. On exit, kill or trap, write
GRAPHICS_RELEASE and restore those values before making the claim available. A later claimant
can poll for any admitted work. The direct framebuffers do not need backup or restoration.
The showcase uses Copper palette entries so it can leave the desktop's working raster palette
alone. Standalone programs use the device controls directly.
[Kernel ownership precedent](../../../spec/abi/kernel-v1.md#sound-device-ownership)

Expose latched and requested Copper selection, faults, buffered raster state and counters, and
Blitter activity and timing through the machine package's side-effect-free video inspection.
The desktop I/O pane and headless and attached MCP consume the same machine observations. Inspecting
a running machine or repeatedly composing it must preserve device bytes and virtual clocks.
[Host debugger](../../adr/0014-host-debugger.md)

## FPGA mapping and timing

Add 2,187,264 bytes of external memory for private raster pages and 262,144 for scratch. Flip
a bank selector at vertical blank. Blitter writes target only the captured backing store and never
become visible to scanout while in progress. Existing direct stores and the new buffered stores
use identical scanout paths. Use a single line-based compositor with line-local Copper state.

Four list banks occupy 262,144 BRAM bits before physical overhead. To produce the same fault
status on the latch edge, maintain an END or invalid tag for each entry as CPU writes are accepted.
A changed entry affects its local tag and tests at the next entry and the entry eight positions
later. A row value lower than its predecessor is invalid. In an otherwise valid prefix, a MOVE
with the same row as the eighth preceding MOVE is the ninth or later write for that row.
Reduce tags to the first terminal index, using registered subgroups and forwarding any tags
changed on the bus-ready edge. Missing END is detectable when no terminal exists. Replicated
header memory or faster internal ports provide the neighboring words needed for one guest
write. The renderer charges the specified precheck cost even when tags are available early.

For display Copper's raster palette baseline, maintain the working palette and two BRAM shadow
banks. Between blanks the inactive shadow mirrors writes and is fully reconciled before the
next latch. At the latch, select the synchronized shadow after forwarding any same-edge write.
The former display bank becomes the next shadow. Reconcile its words from the working palette
over subsequent edges while continuing to mirror guest writes to the inactive bank. Resolve a
same-address reconciliation and CPU write in CPU order, with lane forwarding, or retry the
reconciliation word after the CPU write. A complete 256-word reconciliation plus coincident
writes fits inside 266,666 edges. Scanout sees the newly selected bank for the whole frame.
The v4 presentation registers and scene palette use their existing latch contract.

During a Blitter window there are no scene renderer transfers. Its transfer budget charges two
guest edges for each 16-bit transfer, equivalent to a maximum 16 MB/s, plus row starts. On a
1024 × 768 timing profile with a 48.36 kHz line rate, a 1× scene can require 1,664 indexed bytes
per line for 480 consecutive lines. That is about 80.47 MB/s in that window. The existing
0-wait transactions imply an upper bound of 32 MB/s of CPU payload, and eight 16-bit audio
samples add up to 16 bytes every 362 or 363 guest edges. Peak line-window demand is about
129.2 MB/s with the Blitter. For a 330-edge line, the worst budget is 1,664 scanout, 660 CPU,
330 blit and 16 audio bytes, totaling 2,670 bytes. A 130 MB/s net short-window service target
supplies about 2,681 bytes over those edges.

This is a target for measured net service after turnaround, refresh and row overhead.
Hardware needs show-ahead indexed line buffers and a deterministic arbiter that meets deadlines
within each line. Verify CPU return edges, sound service and row setup directly against the
controller's worst access patterns, including refresh. At 120 MB/s a peak window of 480 lines
would need on the order of 92 KiB of additional prefetched data, or separate memory service.
Check line-buffer depth and peak-window service on the board. The baseline frame-average
estimate alone cannot establish deadline closure. [FPGA verification](../../fpga-and-verification.md)

## Verification

- Independent pixel fixtures exercise both Copper domains, ordered rows, malformed fallback,
  frozen settings, palette and text rules, scene scaling and offsets, rectangle clipping,
  overlap, colour key and fill.
- Edge fixtures cover accepted and refused commands, unchanged destination on rejection, locks
  on the last busy bus edge, same-edge flip, a late flip, cleanup on a completion edge, and a
  disable and re-enable while the private draw page is still busy.
- Save/restore while blitting and while rendering checks exact state, published edge and frame
  bytes. Run the same clock workload with the debugger open and closed.
- Compare the monitor PPM with bytes sent to the desktop at the same vertical blank. Verify
  that the guest showcase ships on the system disk and can exit cleanly.
- Extend `make bench-video` with maximum Copper lists and a band of Blitter traffic whose exact
  deterministic work is separately reported. Validate the complete delivery with `make test`
  and `make test-desktop`.

[Implementation plan](../plans/2026-11-27-copper-blitter.md) · [Delivery graph](../plans/2026-11-27-copper-blitter-delivery.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
