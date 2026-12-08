<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Copper and Blitter implementation plan

- **Date** 2026-11-27
- **Decision** [ADR 0017](../../adr/0017-copper-blitter.md)
- **Contract** [Copper and Blitter design](../specs/2026-11-27-copper-blitter-design.md)
- **Delivery** [Dependency graph and review ledger](2026-11-27-copper-blitter-delivery.md)

## Outcome

The scene Copper changes a frozen scene's rendering by row. The display Copper changes
presentation and indexed colours by raster row. The Blitter copies, fills and colour-key copies
within graphics memory. The guest assembles an image on a hidden page and explicitly requests
a vertical-blank flip. A system disk demo combines a rainbow sky, a split screen, a wobbling logo
and a filled rotating vector object.

## Implementation constraints

- The bus retains a single master. Allocate private device storage through the caller-owned C17
  byte array. Preserve old offsets and disabled-feature bus and presentation behavior.
- Keep scene inputs frozen at SUBMIT and display inputs frozen at vertical blank. Use one frame
  clock and `cons32_video_compose` for desktop, headless export and test images. Inspection never
  advances clocks, consumes input or mutates device state.
- Pay guest timing costs with deterministic edge counts. Resolve exact ready and publish edges,
  including operations accepted or completed on a vertical-blank edge. Document assumed memory
  service and validate the budget independently of host benchmark throughput.
- Encode snapshots field by field. Preserve complete hidden results and all countdown and
  publication state. Reject invalid restores before replacing live state.
- Follow the [coding standard](../../coding-standard.md). Split source files and routines by
  responsibility at the warning thresholds. Run `make check` in each code node and `make test`
  from the repository root before reporting the delivery complete.

## CB01 · Architectural contract

- [x] Write ADR 0017 as Proposed and link it to the technical design. Record owner agreement on
  explicit page flips and require separate owner acceptance to change the ADR status.
- [x] Define list encodings, allowed targets, freeze and error rules, page mapping and publication,
  rectangle bounds, clipping and overlap, locks, interlocks, polling, cleanup and reset.
- [x] Write peripherals v5, bus memory v4, ABI v10 and snapshot v8 against the current baseline.
  Resolve version numbering with ADR 0016 if it reaches main first. Preserve `F005D000` for
  its proposed `RAM_SIZE` register.
- [x] Independently derive worst-case edge counts, storage sizes and alignment cases. Verify the
  FPGA line renderer can apply the row state and perform transfers within the stated assumptions.

## CB02 · Device layout and bus plumbing

- [x] Append canonical storage and add matching constants in C and the Odin bindings. Bump
  ABI and snapshot versions, update layout assertions and initialize the appended storage on reset.
- [x] Add common extension register dispatch and video memory-region routing. Preserve reserved
  addresses, direction and lane checks, wait counts and the old state offsets.
- [x] Define private interfaces for Copper register access and latch hooks, and for Blitter and
  framebuffer access and tick hooks. Leave behavior with the nodes that implement those engines.
- [x] Verify reset and legacy tests through their normal bus and machine entry points.

## CB03 · Copper rendering and display

- [x] Decode and validate list banks, including command values, ordering, END and per-line limits.
  Report a rejected list as a unit. Lock active banks for their specified lifetime.
- [x] Feed scene rows to the existing background and sprite priority logic and charge Copper
  work to `RENDER_EDGES`. Preserve the existing affine rounding rules and sprite budget.
- [x] Apply display moves by raster row in `cons32_video_compose`. Resolve palette selection,
  split presentation and both 1× and 2× mapping there. Preserve legacy text palette behavior.
- [x] Verify hand-computed RGB fixtures for scene and display effects, malformed lists, disabled
  lists, edits after each latch, offset and scale, and the edge charge for scene work.

## CB04 · Blitter and framebuffer pages

- [x] Validate and latch descriptors before modifying memory. Implement copy, fill and colour-key
  copy with coupled framebuffer clipping, range checks and supported overlap order.
- [x] Implement a deterministic busy countdown, source and destination guards, and render
  interlock. Expose command error, busy, remaining and last duration with side-effect-free reads.
- [x] Route buffered framebuffers to draw pages, seal a requested page and flip at vertical blank.
  Tick the Blitter before checking publication. Route selected visible pages into the existing
  compositor and preserve unbuffered CPU access behavior and legacy wait counts.
- [x] Verify exact timing for odd alignment, row setup and masked work, rejected commands, clipping,
  memmove directions, both framebuffers, locks, idle transitions and same-edge flip qualification.
  Disable and re-enable a raster after its first flip while a multi-frame blit targets its draw
  page. Scanout must keep the original private front page when buffered mode resumes.

## CB05 · Snapshot validation and replay

- [x] Validate each new writable field and every impossible active-state combination before restore.
  Check counters, valid bank and page selections, locked descriptors and reserved bytes.
- [x] Save and replay just after START and SUBMIT, while busy, and when a completed draw page is
  sealed for vertical blank. Compare publication edges, final device bytes and composed RGB.
- [x] Test malformed snapshots and old container rejection. Verify sound and medium preservation
  continues to follow reset and snapshot rules.

## CB06 · Host inspection

- [x] Add Copper and Blitter information to the machine I/O view using `video_peek`.
- [x] Render it in the debugger I/O pane and return the same values through MCP, headless and
  desktop-attached where available. Keep serialized responses bounded.
- [x] Exercise nonzero active state and compare inspected versus uninspected runs at the same
  guest clock count. Include debugger pause, step and resume, and verify identical RGB bytes.

## CB07 · Guest API, cleanup and showcase

- [x] Add platform declarations usable by C and HolyC32. Export cooperative `GraphicsAcquire`.
  On task exit, kill or trap, request display cleanup and retire an admitted blit normally.
- [x] Build an original fixed-point rotating vector object from horizontal spans. Use the Blitter
  to fill the object and the Copper for rainbow, split-screen and wobbling logo effects.
- [x] Add the runnable program to `/DEMO` under an 8.3 name distinct from the sound demo `COPPER`.
  Include launch and controls in the system disk guide. Verify normal exit and that the shell can
  be seen again when a kill or trap occurs with the demo's raster and text settings active.

## CB08 · End-to-end verification and measurement

- [x] Extend `make bench-video` with a worst-case Copper and Blitter workload. Report exact guest
  edges separately from render, transfer and composition host times. Smoke-run in the test suite.
- [x] Check independent pixel probes on a deterministic showcase capture. Compare a monitor
  export byte for byte with the SDL-presented bytes at the same virtual blank and with replay.
- [x] Update README, FPGA design budget and provenance for any new original assets. Record measured
  host results and which FPGA timing assumptions still need hardware confirmation.
- [x] Run `make test`, `make test-desktop`, and `make bench-video` from the root on the integrated
  tree. Record the reviewed candidate and evidence in the delivery ledger.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
