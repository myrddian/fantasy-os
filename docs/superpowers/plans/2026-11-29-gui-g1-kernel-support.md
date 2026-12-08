<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# GUI Plan G1: Kernel, LIBGFX and MCP Support for the GUI Session — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement [ADR 0028](../../adr/0028-gui-session-support.md), including its Amendment 1:
- console resize and cursor;
- pixel consoles and the LIBGFX pane backend;
- lending the screen to full-screen programs;
- text consoles and the graphics console (Ctrl+Alt+F1–F9 and F12);
- the scene lease for windowed games;
- faster kernel console scrolling;
- the MCP console record and tools.

Plan G2 builds the GUI shell on top of these.

**Architecture:**
- **New kernel calls** sit beside the ADR 0027 console code, in new focused files: `vcon_resize.c`, `vcon_pixels.c`, `graphics_lend.c`, `graphics_save.c`, `console_switch.c`, `scene_lease.c` and `con_record.c`.
- **LIBGFX** gains a pane backend selected at `gfx_open` time. Its files live in `system/libgfx/pane_*.c`.
- **MCP** gains tools in `mcp/consoles.odin` and `mcp/frame.odin`, which read the new record through `machine.read_kernel_view`.

**Tech Stack:** C (kernel and LIBGFX, in the compiler subset), Odin (MCP), HolyC32 and C test programs, POSIX sh MCP tests.

**Spec:** [ADR 0028](../../adr/0028-gui-session-support.md), whose **Amendment 1 wins where it conflicts with the sections above it**, and the [GUI shell design](../specs/2026-11-28-gui-shell-design.md). Also read [ADR 0027](../../adr/0027-virtual-consoles.md), `spec/abi/kernel-v5.md`, `spec/abi/libgfx-v1.md`, `spec/devices/mmio-v4.md` and `mmio-v5.md` (rasters, the Blitter, the graphics regions), `spec/abi/kernel-v2.md` and `kernel-v4.md` (the info block and the crash record), and `docs/adr/0011-phase5c-kernel.md` (MCP records).

The hardware this plan builds on is in [ADR 0029](../../adr/0029-fast-block-operations.md), [ADR 0030](../../adr/0030-glyph-plane.md) and [ADR 0031](../../adr/0031-blitter-v2.md), with the specs `spec/devices/mmio-v10.md` and `mmio-v11.md`. It provides MOVER, the glyph plane, BlitWait, the Blitter queue, the regions, and snapshot v15 with ABI 18.

## Global Constraints

- **Process:**
  - Read AGENTS.md, CLAUDE.md, `docs/coding-standard.md` and ADR 0028 before each task.
  - `LC_ALL=C make test` before each commit, and `make test-all` once at the end.
  - Never run `make test-selfhost`.
  - Each `make test` target stays under 60 s. test-core fails on main already (jq 1.6 and `$end` in `monitor.sh`), so it is not this plan's to fix.
- **Size limits:** files warn at 300 lines and error at 400, and functions warn at 60 and error at 100. Split files by responsibility rather than cramming.
- **High-level code only.** Plain C with no calling-convention, frame or ISA assumptions: no `__builtin_rdctx` frame reads, no hand-written native code or microcode, no inline machine words. MMIO goes through the existing `__builtin_mmio_*` and the device headers.
- **Exports:** new calls are appended to the end of `kernel/exports.c` in exactly this order. Each task appends its own calls, so the order follows the task order.
  `DiskFree, ConResize, ConCursor, ConCreatePixels, ConSurface, ConDamage, ConDamageTake, PaletteSet, GraphicsLend, GraphicsResume, SceneLease, SceneReturn, SceneLessee`.
  They come after `BlitWait`, then main's pipe exports and `SeqStopStatus`, as main's last exports (rulings G1-R14 and G1-R25). `SceneLessee` was added in Task 7 (ruling G1-R21).
- **`U32 DiskFree(void)`** returns the free data clusters of 512 bytes each, from `fat_free_count()`. It feeds the GUI's who line, and Task 1 adds it.
- **Spec:** new kernel semantics go in `spec/abi/kernel-v6.md`, which the glyph-plane work already created for `BlitWait`. This plan extends it. LIBGFX's go in `spec/abi/libgfx-v2.md`, with `libgfx-v1.md` pointing to it.
- **Error codes:**

  | Code | Meaning |
  | --- | --- |
  | -4 | Bad id, size or buffer |
  | -3 | No pool run or slot |
  | -1 | Not the owner |
  | -6 | Busy |

- **Event types:**
  - **8, resize:** width in bits 7:0, height in bits 15:8.
  - **9, graphics:** subtype in bits 7:0 (1 lent, 2 held, 3 returned), task id in bits 15:8, and bit 16 meaning "ended because the save did not fit".
  - `GetChar` skips both types, and `ConPush` refuses both.
- **Keys (Amendment 1 §A1).** Each key below is the SDL scancode with either Ctrl (224, 228) and either Alt (226, 230) held.

  | Key | Scancode | Effect |
  | --- | --- | --- |
  | Ctrl+Alt+F1 to F9 | 58 to 66 | Show consoles 1 to 9 in text mode |
  | Ctrl+Alt+F12 | 69 | Show the graphics console. While a borrower holds the screen, it holds the borrower and returns the screen to the lender |
  | Ctrl+Alt+F10, F11 | 67, 68 | Reserved |
- **Pixel surfaces:**
  - 1 byte per pixel, `w` a multiple of 4 from 4 to 1024, and `h` from 1 to 768.
  - They use pool pages owned with the console.
- **Console record:**
  - Info-block word 18 (byte 72) holds its address, since main's workspace bridge took words 15 to 17 (ruling G1-R15), and the record's version word is 1.
  - The layout is fixed in `kernel-v6.md`, where Task 2 writes it.
  - The record has 64 entries.
  - The request slot holds 16 events.
- **Timing is measured, not validated (owner).** No speed assertions go in any test.
  - Measure with `make bench-console`, `make test-emulator-performance` and `make bench-video`, run on their own after each task, and log the results in `docs/research/perf-log.md`.
  - `bench-console` must not regress beyond host spread. Task 8 should make it much faster.
- **No visible change for a SHELL session.** Every existing console test passes unchanged.
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A pane resized while its program prints.** The grid stays consistent, nothing is written outside the new grid, and the program sees one type-8 event. Task 1 tests this.
2. **A pixel console freed while its program draws.** The surface pages are not reused until that program ends. Task 3 tests this.
3. **A held borrower killed by the shell,** and a lender that ends while lent. The saved state is freed and ownership ends up correct. Task 5 tests this.
4. **The return key when the pool can't hold the save.** The borrower is ended, the event carries bit 16, and the lender gets the screen. Task 5 tests this.
5. **`console_send` to a console whose queue is full or not yet allocated.** It reports how many events were pushed and never hangs. Task 2 tests this.
6. **Console switching while a borrower holds the screen.** Ctrl+Alt+F3, then Ctrl+Alt+F12, gives the lender the screen with the borrower held. Nothing is shown twice and nothing is lost. Task 6 tests this.
7. **A scene lessee that ends or traps.** The scene engine returns to the owner with the scene presentation intact, and a second lease works. Task 7 tests this.

---

### Task 1: `ConResize`, `ConCursor` and the resize event

**Files:**
- **New:** `kernel/vcon_resize.c`.
- **Changed:** `kernel/vcon_calls.c` (`ConPush` refuses types 8 and 9), `kernel/input_queue.c` and the `GetChar` path (skip types 8 and 9), `kernel/exports.c`, `kernel/include/kernel.h` and `compiler/runtime/include/cons32.h`.
- **Tests:** `kernel/test/vcon_resize_test.c`.
- **Spec:** `spec/abi/kernel-v6.md`, which starts here with a pointer from `kernel-v5.md`.

**Interfaces:**
- **Produces:**
  - `I32 ConResize(I32 id, I32 w, I32 h)`
  - `I32 ConCursor(I32 id, I32 *x, I32 *y)`
  - `U32 DiskFree(void)`, exported first
  - event type 8
  - `CONS32_EVENT_RESIZE 8` and `CONS32_EVENT_GRAPHICS 9` in `cons32.h`

- [ ] **Step 1: Write failing tests.**
  - **Shrinking.** An 80 × 30 console holding rows "R0".."R29" resized to 40 × 10 keeps rows "R20".."R29" at rows 0–9. A cursor at (70, 29) becomes (39, 9). `ConChanged` rises, and the queue holds one event `0x08000A28`.
  - **Growing.** Resizing to 128 × 64 keeps all 30 rows at the bottom of the grid and blank-fills the rest.
  - **A wrapped ring.** A console whose ring has wrapped resizes correctly.
  - **Errors.** Width 0 or 129 and height 65 return -4. A caller that isn't the owner gets -1. A failed pool run returns -3 and keeps the old grid.
  - **Events.** `ConPush(id, 0x08000101)` and `ConPush(id, 0x09000001)` return -4. `GetChar` skips a queued type 8 and returns the next character.
  - **`ConCursor`** works on another task's console, and returns -4 for a free id.
  - **`DiskFree`** drops by 3 after a 1,500-byte `FileWrite` and returns to its old value after `FileDelete`.
  - **Review Focus 1.** A child task printing in a loop while the owner resizes twice ends with a consistent grid. `ConCells` returns the new size and no cell outside it changes.
- [ ] **Step 2: Run** `LC_ALL=C make test-kernel`. Expect FAIL.
- [ ] **Step 3: Implement.** Allocate the new grid before freeing the old one, so that the old grid survives a failure. Interrupts stay off only around the swap.
- [ ] **Step 4: Run** `LC_ALL=C make test` and `make bench-console`. Expect PASS, within 5%.
- [ ] **Step 5: Commit** `kernel: ConResize, ConCursor and the resize event`.

### Task 2: The MCP console record and the console tools

**Files:**
- **Kernel:**
  - `kernel/con_record.c`, new: keeps the record and services the request slot from the timer tick;
  - `kernel/kernel.h`, for info-block word 18 (ruling G1-R15);
  - the vcon files, which call `con_record_update(id)` wherever kind, owner, size, top, cursor, changes or shown change.
- **MCP:** `mcp/consoles.odin` and `mcp/frame.odin` (new), `mcp/tools.odin` (tool list and `TOOL_COUNT`), and the machine's `read_kernel_view` helpers.
- **Tests:** `kernel/test/con_record_test.c`, `tests/integration/kernel/consoles_mcp.sh` and its make target `test-consoles-mcp`, added to `test:`.
- **Spec:** `kernel-v6.md` gets the record layout. The MCP tool descriptions go wherever the existing tools are documented.

**Interfaces:**
- **Consumes:** Task 1.
- **Produces:**
  - **The record,** as follows:
    - a header of version 1, entry count 64 and entry size;
    - 64 entries with the fields ADR 0028 §5 lists, each ending in a sequence word;
    - the request slot: `seq, done, id, count, events[16]`.
  - **`void con_record_update(int32_t id)`.**
  - **The MCP tools:**
    - `console_list`, with no arguments, which returns `[{id, kind, owner, w, h, cursor_x, cursor_y, changes, shown}]`;
    - `console_cells {id}`, which returns `{w, h, lines[]}`, CP437 mapped as in `console_read`, with trailing blanks trimmed;
    - `console_send {id, text? | events?, clocks?}`, which returns `{pushed}`;
    - `frame_read {x, y, w, h, layer?}` (Amendment 1 §A6).
      - It returns `{w, h, rows[]}` as hex strings of the composed RGB from `cons32_video_compose`, which is what the screen shows: scene, regions and glyph plane.
      - With `layer: "raster"` it returns the displayed raster page's palette indices instead.
      - It is limited to 64 × 64 per call.

- [ ] **Step 1: Write failing tests.**
  - **Kernel.** The record shows console 1 as kind 1, shown, 80 × 30. `ConCreate(40, 10)` adds an entry with the creator as owner. `ConFree` turns it back to kind 0. Every entry's sequence word moves on each update.
  - **The request slot.** A request of 3 events to a console whose foreground is reading delivers them in order, and done equals seq after one tick.
  - **MCP, from SHELL plus `/BIN/TST/VCON`.**
    - `console_list` lists the test's console.
    - `console_cells` shows the `LS` listing there while `console_read` still shows SHELL.
    - `console_send {id, text:"q"}` ends a `MORE` running there.
    - `frame_read` of a 4 × 4 block after `/DEMO/GFXPANEL` draws returns that panel's RGB, and with `layer: "raster"` its colour index. Over glyph-plane cells, the composed RGB shows the glyph.
  - **Review Focus 5.** `console_send` of 300 events to a console with no foreground reader returns `pushed` < 300 without hanging. `console_send` to a free id returns an error.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** The host writes the request only while the machine is stopped between run calls, then runs clocks in steps until done equals seq, giving up after `clocks` (default 2,000,000).
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel, mcp: the console record and console tools`.

### Task 3: Pixel consoles, damage and `PaletteSet`

**Files:**
- **New:** `kernel/vcon_pixels.c`.
- **Changed:** `kernel/vcon.h` (kind and surface fields), `kernel/vcon_calls.c` (`ConFree` defers freeing the surface), the task-end path (frees deferred surfaces), `kernel/graphics.c` or a new `kernel/palette.c` (`PaletteSet`), and the exports and headers.
- **Tests:** `kernel/test/vcon_pixels_test.c` and a program `tests/kernel/programs/pixels.c`, run from `vcon.sh` or a new `pixels.sh`.
- **Spec:** `kernel-v6.md`.

**Interfaces:**
- **Consumes:** Tasks 1–2 (`con_record_update` reports kind 2 and the surface).
- **Produces:**
  - `I32 ConCreatePixels(I32 w, I32 h)`
  - `I32 ConSurface(I32 id, U8 **pixels, I32 *w, I32 *h)`
  - `I32 ConDamage(I32 id, I32 x, I32 y, I32 w, I32 h)`
  - `I32 ConDamageTake(I32 id, I32 *rect)`
  - `I32 PaletteSet(I32 index, U32 rgb)`

- [ ] **Step 1: Write failing tests.**
  - **Creating.** `ConCreatePixels(256, 192)` gives a surface of 49,152 zero bytes in RAM. Widths 254 and 1028 and height 769 return -4.
  - **`ConSurface`** succeeds for the owner and for a child started with `ConChildren(id)`, returns -1 for an unrelated task, and returns -4 for a text console.
  - **Damage.** `ConDamage(id, 10, 10, 5, 5)` then `ConDamage(id, 20, 0, 4, 4)` merge so that `ConDamageTake` writes `10, 0, 14, 15` and returns 1; a second take returns 0. Damage is clipped to the surface, and `ConChanged` rises with each call.
  - **`ConResize`** of a pixel console returns -4.
  - **`PaletteSet`:**
    - `PaletteSet(16, 0x123456)` from any task writes raster palette entry 16.
    - `PaletteSet(3, x)` from a task that isn't the graphics owner returns -1.
    - Index 256 returns -4.
  - **Review Focus 2.** A child keeps writing its surface after the owner calls `ConFree`. The surface pages stay out of the pool, and a `PagesTake` in between gets other pages. After the child ends, the pages are back.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: pixel consoles, damage and PaletteSet`.

### Task 4: The LIBGFX pane backend

**Files:**
- **New in `system/libgfx/`:**
  - `pane_session.c`, which chooses the backend in `gfx_open` and handles present and wait;
  - `pane_draw.c`, for clip, pixel, the lines, rect and fill;
  - `pane_text.c`, for glyphs read from Font RAM;
  - `pane_bitmap.c`, for RAM bitmaps, blit and keyed blit.
- **Changed:** `system/libgfx/session.c`, whose dispatch makes every call that isn't supported in a pane return `CONS32_GFX_REFUSED`.
- **Tests:** a guest test program `tests/libgfx/pane.c` (or next to the existing LIBGFX tests) and its integration script.
- **Spec:** `spec/abi/libgfx-v2.md`.

**Interfaces:**
- **Consumes:** Task 3's calls.
- **Produces:**
  - **The pane session.** `gfx_open(CONS32_GFX_DEFAULT, 0)` on a pixel console opens a pane session whose raster is the surface, with the clip set to the surface.
  - **Presenting.** `gfx_present(&fence)` calls `ConDamage` with the union of drawing since the last present and returns OK.
  - **Waiting.** `gfx_wait_frame` sleeps until the next frame: one 16 ms tick (*ruling*).
  - **The palette.** `gfx_palette_set` calls `PaletteSet`.
  - **Refused calls.** The scene, Copper and buffered-bands calls, and every mode other than DEFAULT, on a pixel console return `CONS32_GFX_REFUSED`.

- [ ] **Step 1: Write failing tests.**
  - **Drawing.** On a 64 × 32 pixel console, a child draws `gfx_fill(0,0,64,32,5)`, `gfx_pixel(3,4,9)`, `gfx_line(0,0,63,31,7)` and `gfx_text(0,16,"A",1,2,TRANSPARENT)`, then presents. The surface bytes match expected values: the fill, the pixel, the line's end points, and the glyph's first row from Font RAM.
  - **Damage.** `ConDamageTake` covers the whole surface.
  - **Bitmaps.** A bitmap uploaded and keyed-blitted at (60, 30) is clipped to the surface.
  - **Refusals.** `gfx_scene_submit` returns REFUSED, and `gfx_open(CONS32_GFX_BUFFERED_1024, 0)` on a pixel console returns REFUSED.
  - **Text consoles.** The existing LIBGFX tests on a text console pass unchanged.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
  - **Bitmaps** are allocated from the program's C library heap, never from graphics scratch.
  - **Fills, copies and keyed copies** use the rectangle operations, through `cons32_block.h` (`cons32_fill_rect`, `cons32_copy_rect`, `cons32_copy_rect_key`).
  - **Lines** use the v11 tie rule, the same as LIBGFX's other paths.
  - **`gfx_blit_mode`** applies to every pane drawing call, as a read-modify-write (ruling B-R18 of the Blitter v2 plan).
  - **Refused in a pane session:** the glyph-plane calls, the queue calls, `gfx_expand`'s Blitter path and `gfx_region_set`. They return `CONS32_GFX_REFUSED`, and `gfx_expand` falls back to the CPU.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `libgfx: the pane backend on pixel consoles`.

### Task 5: Lending the screen, the hold key and `GraphicsResume`

**Files:**
- **New:**
  - `kernel/graphics_lend.c`, for lend, borrow and the event;
  - `kernel/graphics_save.c`, for saving and restoring the graphics regions;
  - the held task state in the scheduler (`kernel/sched.c` and `task.c`), shown as `held` in `TaskInfo`, SHELL `ps` and MCP `task_list`.
- **Changed:** `kernel/graphics.c`, `kernel/input.c` (the return key), `kernel/sound.c` (silencing on hold) and the exports.
- **Tests:** `kernel/test/graphics_lend_test.c` and a program `tests/kernel/programs/lender.c` with `tests/integration/kernel/lend.sh`.
- **Spec:** `kernel-v6.md`.

**Interfaces:**
- **Consumes:** Task 1's events, and Task 2's tools for the integration test.
- **Produces:**
  - `I32 GraphicsLend(I32 on)`, which returns -1 unless the caller is the graphics owner
  - `I32 GraphicsResume(I32 task)`, which returns -4 unless the task is held and was lent by the caller
  - event type 9
  - the `held` task state

- [ ] **Step 1: Write failing tests.**
  - **Borrowing.** The lender acquires, sets raster 1 and calls `GraphicsLend(1)`. A child on another console calls `GraphicsAcquire()` and gets 0, and its console becomes shown. The lender's queue gets `0x0900xx01`, with the child's id in bits 15:8.
  - **Without lending,** the same acquire returns -6.
  - **The hold key.** Pushing Ctrl+Alt+F12 while the child fills its draw page:
    - stops the child being scheduled, and `TaskInfo` reports it held;
    - restores the lender's registers and shows its console;
    - queues `0x0900xx02`.
  - **Resuming.** `GraphicsResume(child)` restores these byte for byte, checked on chosen words, and the child runs again:
    - scratch, tile RAM, the palettes and both pages;
    - the glyph map, glyph RAM and glyph registers;
    - the region table;
    - BLIT_MODE, BLIT_END_XY and the queue registers (Amendment 1 §A3).
  - **The borrower's starting state.** It starts with the identity region table, the glyph plane off, BLIT_MODE replace and BLIT_QUEUE_CONTROL clear.
  - **The lender's queue.** It is cancelled, and the Blitter has gone idle, before the save.
  - **Ending.** A borrower that ends makes the lender the owner, and `0x0900xx03` arrives.
  - **Review Focus 3:**
    - `TaskKill` of a held child frees its saved pages, and `MemInfo` free pages return to their value before the hold.
    - A lender that ends while lent leaves the borrower owning until it ends, after which nobody owns.
  - **Review Focus 4.** With the pool too small for the save (take pages first), the return key ends the child, queues `0x0901xx03`, and leaves the lender the owner.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
  - **Save and restore** with MOVEW, in steps of at most 8,000 clocks, with interrupts on between steps. That is the same limit the console code keeps. The estimate is about 0.4 s for 2.4 MiB.
  - **Record** the measured save and restore times in ADR 0028. They come from a bench, not a test.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: lending the screen, the hold key and GraphicsResume`.

### Task 6: Text consoles and the graphics console

**Files:**
- **New:** `kernel/console_switch.c`, which replaces the planned `rescue.c`.
- **Changed:** `kernel/input.c` and Task 5's save helpers.
- **Tests:** `tests/integration/kernel/console_switch.sh`. It uses `/DEMO/GFXPANEL`, or a small test program that takes raster 1 and loops.
- **Spec:** `kernel-v6.md`. It replaces kernel-v5's line "changes neither the display mode nor graphics ownership".

**Interfaces:**
- **Consumes:** Task 5's save helpers and hold path.
- **Produces:** Amendment 1 §A1:
  - Ctrl+Alt+F1 to F9 show consoles 1 to 9 in 640 × 480 text mode, through the text plane;
  - Ctrl+Alt+F12 shows the graphics console, and holds a borrower if one has the screen;
  - the display state is saved on leaving graphics and restored on return.

- [ ] **Step 1: Write the failing tests.**
  - **Entering text.** A program holds raster 1 with the glyph plane and a region on. Ctrl+Alt+F1, pushed through MCP `input_push`, gives:
    - `console_read` showing SHELL's prompt;
    - RASTER reading 0.
  - **Back to graphics.** Ctrl+Alt+F12 restores these exactly, and the program never stopped running:
    - raster 1;
    - the palette;
    - the glyph registers;
    - the region table;
    - the program's console.
  - **Using console 1.** From console 1's SHELL, `ps` lists the graphics program, and `kill` ends it.
  - **Consoles 2 to 9.** Ctrl+Alt+F3 on a session with console 3 shows console 3. A missing console is ignored.
  - **A console larger than 80 × 30** shows its bottom-left 80 × 30.
  - **Review Focus 6.** With a borrower holding the screen:
    1. Ctrl+Alt+F3 shows console 3.
    2. Ctrl+Alt+F12 then holds the borrower and gives the lender the screen.
  - **A text-only session.** The existing ADR 0027 rescue test, `vcon.sh` or `input_console_test.c`, passes unchanged.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel: text consoles and the graphics console`.

### Task 7: The scene lease

**Files:**
- **New:** `kernel/scene_lease.c`.
- **Changed:**
  - `kernel/graphics.c`, for task end;
  - the exports;
  - LIBGFX `system/libgfx/session.c`, `scene.c` and `blit*.c`, for the lessee's session.
- **Tests:**
  - `kernel/test/scene_lease_test.c`;
  - a guest program `tests/kernel/programs/scenepane.c`, with `tests/integration/kernel/scene_lease.sh`.
- **Specs:** `kernel-v6.md` and the LIBGFX spec.

**Interfaces:**
- **Consumes:** graphics ownership from Task 5.
- **Produces:**
  - `I32 SceneLease(I32 task)`: only the graphics owner may call it. It returns -1 if the caller isn't the owner, -4 for a bad task and -6 if a lease is already held.
  - `I32 SceneReturn(void)`: the lessee or task end may call it.
  - **What the lessee owns:** scene registers, tile RAM, maps, the sprite table, the scene palette, the scene Copper banks and SUBMIT.
  - **What the owner keeps:** the raster, the presentation registers, the display Copper, the glyph plane and the regions.
  - **Blitter calls in the lessee's LIBGFX session** return `CONS32_GFX_REFUSED` (*ruling*: the Blitter stays with the owner).

- [ ] **Step 1: Write the failing tests.**
  - **A game in a pane.** The owner, in raster 1, leases to the guest. The guest sets up tiles and sprites and submits, and the owner places the scene with PRESENT_ORIGIN, the clip and the key. `frame_read` then shows the scene inside the pane rectangle only.
  - **The lessee's Blitter.** `gfx_blit` from the lessee returns REFUSED. MOVER into tile RAM works.
  - **Review Focus 7.** The lessee traps; the lease returns and a second lease succeeds.
  - **Not the owner.** `SceneLease` from a non-owner returns -1.
- [ ] **Step 2: Run.** Expect FAIL.
- [ ] **Step 3: Implement.** The lease is cooperative, like graphics ownership: LIBGFX checks it, and the kernel records it for task end.
- [ ] **Step 4: Run** `LC_ALL=C make test`. Expect PASS.
- [ ] **Step 5: Commit** `kernel, libgfx: the scene lease`.

### Task 8: Faster console scrolling, and the FPGA block-RAM tally

**Files:**
- **Changed:**
  - `kernel/vcon_screen.c`, `vcon_blank.c` and `vcon_grid.c`, for the block path;
  - `docs/fpga-and-verification.md`, for the tally;
  - `docs/research/perf-log.md`.
- **Tests:** the existing vcon kernel tests and `vcon_ring_test.c`, plus a new refusal-fallback test.

**Interfaces:**
- **Produces:** Amendment 1 §A5:
  - one MOVEW per repainted row into text RAM;
  - FILLW for blank rows;
  - one row per `kernel_lock`;
  - a fallback to the loop when MOVEW returns a nonzero refusal count.

- [ ] **Step 1: Write the failing test.** Text RAM refusing a write, simulated by a test hook, makes the presenter fall back and still leaves text RAM equal to the grid. All existing console tests pass unchanged.
- [ ] **Step 2: Implement.**
  - **Measure first.** Run `make bench-console` on its own before and after, and log both in the perf log. The scroll row was 64,305 clocks.
  - **Keep interrupts-off spans short.** None may grow beyond 8,295 clocks.
  - **Add the block-RAM tally** to `docs/fpga-and-verification.md` (Amendment 1 §A8). List each block RAM in KiB against about 696 KiB on the reference board: the text plane, the font, the palettes, the Copper banks, the glyph map, glyph RAM and the region table.
- [ ] **Step 3: Run** `LC_ALL=C make test`, then once `LC_ALL=C make -k test-all`. Expect PASS, apart from the known test-core jq failure.
- [ ] **Step 4: Commit** `kernel: console scrolling on the block path; FPGA block-RAM tally`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
