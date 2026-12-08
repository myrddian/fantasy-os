<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Glyph Plane and Blitter Signalling — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement [ADR 0030](../../adr/0030-glyph-plane.md):
- a hardware glyph plane over the 1024 × 768 raster, a cell map and glyph RAM drawn by the scanout;
- a Blitter completion interrupt, and waits instead of errors on Blitter locks;
- LIBGFX calls, `BlitWait` and an MCP reader.

**Architecture:**
- **The video device** in `hardware/devices/` gains the two memory ranges, three latched registers and a composition step, in new focused files.
- **The snapshot** carries the new state.
- **Software:**
  - LIBGFX adds plain C calls over the registers;
  - the kernel's graphics ownership clears and saves the new state;
  - MCP reads the map.

**Tech Stack:** C17 hardware model, Odin bindings, MCP and tests, C guest code, POSIX sh integration tests.

**Spec:** [ADR 0030](../../adr/0030-glyph-plane.md). Also read:
- [peripherals v4](../../../spec/devices/mmio-v4.md), on registers and composition;
- [peripherals v5](../../../spec/devices/mmio-v5.md);
- [peripherals v9](../../../spec/devices/mmio-v9.md), the newest device spec;
- [bus memory v4](../../../spec/bus/memory-v4.md) and [bus memory v6](../../../spec/bus/memory-v6.md);
- the newest snapshot format in `spec/snapshots/` (v13);
- `docs/fpga-and-verification.md`, on the text plane.

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0030 before each task.
  - Run `LC_ALL=C make test` before each commit, and `make test-all` once at the end.
  - Never run `make test-selfhost`.
  - Each `make test` target stays under 60 s.
- **FPGA-implementable (owner).**
  - The model describes what a block-RAM scanout does: one map read and one glyph-row read per cell, from state latched at vertical blank.
  - No host-only shortcut changes what the guest sees.
- **Exact values from ADR 0030:**
  - **Map:** `F02A0000–F02ABFFF`, 128 × 96 cells of 32 bits, stride 512 bytes.
  - **Glyph RAM:** `F02B0000–F02B7FFF`.
  - **Registers:** `0F0` GLYPH_CONTROL, `0F4` GLYPH_FONT and `0F8` GLYPH_ORIGIN, latched at vertical blank.
  - **Cell bits:** glyph 11:0, foreground 19:12, background 27:20, transparent 28, reserved 31:29.
  - **Cell sizes:** 0 is 8 × 16, 1 is 8 × 8, 2 is 16 × 16. Value 3 and set reserved bits return ERROR.
  - **Reset:** glyphs 0–255 are the boot font and the map is zero.
  - **Blitter interrupt:** source bit 7 BLIT, and IRQ_MASK `FF`.
  - **Lock waits:** only the Blitter's operand locks wait. The sealed draw page, render locks and Copper locks keep their v5 behaviour.
  - **LIBGFX blit bands:** at most 32,768 edges each.
- **Unchanged:**
  - Raster 0 and the v2 text plane are unchanged, and every existing video, text and SHELL test passes as it does today.
  - The emulator's `test-emulator-performance` guest MHz must not drop. Composition skips the plane entirely while it is disabled.
- **Timing is measured, not validated (owner).** Performance numbers come from benches (`make bench-video` and `make test-emulator-performance`, run on their own), never from assertions in test targets.
- **Program code stays high-level.** The GUI and programs use only LIBGFX calls, never the registers.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A register write in the middle of a frame.** A GLYPH_FONT or GLYPH_CONTROL write during scanout changes nothing until the next vertical blank. Map and glyph RAM writes show as soon as the scanout reaches them, as text RAM does. Task 1 tests this.
2. **Cells at the raster edge,** with a negative GLYPH_ORIGIN or with 16 × 16 cells at column 63. Nothing is drawn outside 1024 × 768, and nothing wraps to the other side. Task 1 tests this.
3. **A snapshot taken while the plane is shown** restores to the identical composed frame. Task 3 tests this.
4. **A task that owned graphics ends.** The plane is disabled, the next owner sees GLYPH_CONTROL at 0, and the map keeps its bytes, as the framebuffer does. Task 4 tests this.
5. **A CPU access to the Blitter's destination in the middle of a blit,** from a plain STORE, a MOVEW and a MOVER. Each waits, then completes with the idle-Blitter result, and no trap occurs. Task 2 tests this.
6. **The glyph number past the end of glyph RAM,** for example GLYPH_FONT 2,047 plus glyph 5. It wraps modulo 32,768 bytes, as ADR 0030 says. Task 1 tests this.

---

### Task 1: The device — memory, registers and composition

**Files:**
- **New, in `hardware/devices/`:** `video_glyph.c` (memory and registers) and `video_glyph_compose.c` (the composition step).
- **Changed:**
  - `hardware/devices/video_window.c` and `video_registers.c`, which route the new ranges and offsets;
  - `video_compose.c`, which calls the step;
  - `video_internal.h` and `hardware/include/cons32_devices.h`.
- **Specs:** `spec/devices/mmio-v10.md` and `spec/bus/memory-v7.md` (new), with v9 and v6 pointing to them.
- **Tests:** `simulator/machine/video_glyph_test.odin` (new).

**Interfaces:**
- **Produces:**
  - the bus behaviour of ADR 0030 §1 and §2;
  - the composition of §3;
  - `cons32_video_glyph_reset(...)`, called from the device reset, which loads the boot font into glyphs 0–255.

- [ ] **Step 1: Write the failing tests** in `video_glyph_test.odin`:
  - **A visible glyph.** With raster 1 enabled, GLYPH_CONTROL 1 and cell (0, 0) = glyph 65, foreground 15 and background 1, the composed pixels of the cell equal Font RAM's `A` rows in palette 15 on palette 1.
  - **Transparency.** With bit 28 set, the clear pixels equal the raster pixels below.
  - **Cell sizes.** 8 × 8 and 16 × 16 cells read the glyph bytes the ADR defines.
  - **The font base.** GLYPH_FONT 256 with glyph 0 draws glyph 256.
  - **Latching.** A GLYPH_FONT write after vertical blank changes nothing until the next one (Review Focus 1).
  - **Edges.** Origin (−4, −8) clips at the left and top. 16 × 16 cells at column 63 stop at x 1023 (Review Focus 2).
  - **Wrap.** Glyph RAM wraps modulo 32,768 (Review Focus 5).
  - **Errors.** Cell size 3, reserved register bits and a disabled plane in raster 0 all leave the old behaviour.
- [ ] **Step 2: Run** `LC_ALL=C make test-graphics`. Expect FAIL.
- [ ] **Step 3: Implement.** Composition is a per-cell loop that is skipped when the plane is disabled, so idle cost is one branch per frame.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS. Then run `make test-emulator-performance` on its own and compare it with the number before this task.
- [ ] **Step 5: Commit** `video: glyph plane memory, registers and composition`.

### Task 2: The Blitter completion interrupt and lock waits

**Files:**
- **Changed:**
  - `hardware/devices/irq.c` and `internal.h`, for the 8-bit mask and source 7;
  - `video_blit.c`, which raises source 7 on retirement;
  - `video_window.c` and the bus response path, so a Blitter-locked access returns not ready instead of ERROR.
- **Specs:** `spec/devices/mmio-v10.md`, a section "Blitter signalling" that states ADR 0030 §6 exactly.
- **Tests:** `simulator/machine/video_blit_signal_test.odin` (new).

**Interfaces:**
- **Consumes:** Task 1's mmio-v10 spec file.
- **Produces:**
  - interrupt source bit 7 (`CONS32_IRQ_BLIT`, bit value `0x80`, in `hardware/include` and the guest headers that define `CONS32_IRQ_VBLANK`);
  - an 8-bit IRQ_MASK;
  - wait-on-lock bus behaviour.

- [ ] **Step 1: Write the failing tests** in `video_blit_signal_test.odin`:
  - **The interrupt.** A 64 × 64 copy sets PENDING bit 7 in the tick of edge `start + BLIT_EDGES − 1`, and not before. An empty operation sets it on its START edge. ACK clears it.
  - **Waiting.** During a blit into the draw page, a CPU STORE, a MOVEW and a MOVER to that page all wait. Each completes on the edge after retirement, writes its data and raises no trap (Review Focus 5).
  - **Locks that keep v5 behaviour.** A store to a sealed draw page still returns ERROR, and a tile RAM store while the renderer is busy still returns ERROR.
  - **Widths.** ENABLE and PENDING keep 8 bits, and bits 31:8 read zero.
- [ ] **Step 2: Run** `LC_ALL=C make test-copper-blitter test-devices`. Expect FAIL.
- [ ] **Step 3: Implement.** The wait reuses the lock comparison: while it holds, the access stays latched with READY low, and its wait counter keeps counting.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS. Check that existing tests that expected ERROR on a Blitter lock now expect a wait. Change only those tests, and list them in the commit message.
- [ ] **Step 5: Commit** `video: Blitter completion interrupt; Blitter locks wait instead of failing`.

### Task 3: Snapshots

**Files:**
- **Spec:** `spec/snapshots/format-v14.md` (new).
- **Code:** the video snapshot code in `hardware/` and `simulator/`, following the v13 pattern.
- **Tests:** a snapshot round-trip test next to the existing video snapshot tests.

**Interfaces:**
- **Consumes:** the state from Tasks 1 and 2.
- **Produces:** snapshot v14 holding the map, glyph RAM and the three registers, with their display copies, and the 8-bit interrupt registers. v13 files load with the reset glyph state.

- [ ] **Step 1: Write the failing test.** Enable the plane with a few cells, snapshot, restore, and compare the composed frame byte for byte (Review Focus 3). A v13 snapshot still loads.
- [ ] **Step 2: Run** the snapshot test target. Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `snapshot v14: glyph plane state`.

### Task 4: LIBGFX, the kernel and MCP

**Files:**
- **LIBGFX:**
  - `system/libgfx/glyphs.c` (new);
  - `system/include/cons32_gfx.h`;
  - the `LIBGFX_NAMES` list in the `Makefile`;
  - `spec/abi/libgfx-v1.md` "Glyph plane", or `libgfx-v2.md` if Plan G1 has created it.
- **Kernel:**
  - the graphics task-end restore in `kernel/`, which clears GLYPH_CONTROL;
  - `kernel/sched.c`, which enables, acknowledges and wakes on source 7 as it does for vertical blank;
  - `BlitWait`, appended to `kernel/exports.c`, with `spec/abi/kernel-v6.md` created for it (Plan G1 extends that file).
- **LIBGFX blits:** `system/libgfx/blit.c`, which splits blits into bands and waits with `BlitWait`.
- **MCP:**
  - `mcp/glyphs.odin` (new);
  - the tool list in `mcp/tools.odin`.
- **Tests:**
  - `tests/integration/graphics/glyphs.c` (new) and a test script run by `test-libgfx`;
  - an MCP test for `glyph_read`.

**Interfaces:**
- **Consumes:** Tasks 1 to 3.
- **Produces:**
  - **`Cons32GfxGlyphs`** with fields `enabled`, `cell` (0, 1 or 2), `font` and `origin_x` / `origin_y`;
  - **`Cons32DeviceStatus gfx_glyphs(const Cons32GfxGlyphs *config)`**;
  - **`Cons32DeviceStatus gfx_glyph_cells(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t count)`**, which writes one row run that must stay inside the 128-column row;
  - **`Cons32DeviceStatus gfx_glyph_load(uint32_t first, const uint8_t *bits, uint32_t bytes)`**;
  - **`uint32_t gfx_glyph_cell(uint32_t glyph, uint32_t fg, uint32_t bg, uint32_t transparent)`**, which packs a cell;
  - **`I32 BlitWait(void)`**, which returns 0 once the Blitter is idle and sleeps until source 7 meanwhile;
  - **LIBGFX blits** that are banded to at most 32,768 edges each and wait with `BlitWait` rather than polling;
  - **MCP `glyph_read`.** It takes `{x, y, w, h}` and returns `lines` (text, CP437 mapped to Unicode as `console_read` does) and `cells` (the raw words).

  The calls require an open session in a 1024 mode and return `CONS32_DEVICE_INVALID` otherwise.

- [ ] **Step 1: Write the failing tests:**
  - **Text through MCP.** `glyphs.c` opens BUFFERED_1024, enables 8 × 16 cells, writes `HELLO` at (2, 3) in colours 15 and 1, and presents. MCP `glyph_read` of that rectangle returns `HELLO`.
  - **Graphics task end.** After the program ends, GLYPH_CONTROL reads 0 (Review Focus 4).
  - **The arguments.** `gfx_glyph_cells` past column 128 returns `CONS32_DEVICE_INVALID`.
  - **BlitWait.** A program starts a full-page `gfx_blit` and calls `BlitWait`, which returns after the blit. A timer interrupt is still serviced while it waits, shown by the tick count rising.
  - **Banding.** The existing LIBGFX blit tests still pass, with the same pixels.
- [ ] **Step 2: Run** `LC_ALL=C make test-libgfx test-mcp`. Expect FAIL.
- [ ] **Step 3: Implement.** `gfx_glyph_cells` copies with `memcpy`, which takes ADR 0029's block path.
- [ ] **Step 4: Run** `LC_ALL=C make test`, then once `LC_ALL=C make test-all`. Expect PASS, apart from the known test-core jq 1.6 failure.
- [ ] **Step 5: Commit** `libgfx, kernel, mcp: glyph plane calls, BlitWait, banded blits, glyph_read`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
