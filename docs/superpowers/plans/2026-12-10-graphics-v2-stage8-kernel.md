<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 8: The Kernel and the Callers

> **Replaced for V2 machines** by [the V2 library plan](2026-12-11-graphics-v2-library.md)
> (its ruling N7) and [kernel ABI v9](../../../spec/abi/kernel-v9.md). Tasks 3 to 5 here
> (partitions, the reserve, copy frames, the V2 save) are not built. This plan is kept for its
> accepted rulings and its caller list.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the whole system run on a V2 machine as it runs on a V1 machine: one kernel image
that owns, lends, holds and resumes the screen on either device, and no program outside LIBGFX and
the kernel's device layer that names a graphics register or graphics memory.

**Architecture:** No kernel specification covers a V2 machine, so Task 1 writes one, kernel ABI
v9, as a draft full of rulings, before any code. The kernel then gets a small device layer,
`kernel/gfx_device*`, bound once at boot from SYSTEM_FEATURES bit 3: every kernel file that today
writes a Blitter, queue or buffered-raster register calls the layer instead. `BlitWait` returns at
once on V2, where source 7 never rises. A hold on V2 saves block-RAM memories and the working
banks with CPU copies, as today, and saves VRAM with one command list of `COPY` transfers into the
2 MiB that the LIBGFX VRAM map reserves for the kernel; a resume copies them back and publishes
one frame that rebinds the borrower's pages. Two things cannot be copied in the space there is,
TRAM and the bitmap heap, so the kernel tells LIBGFX about them instead: `GraphicsEpoch` counts
screen handovers, and `GraphicsPartition` gives each claimant a quarter of the bitmap heap. The
last tasks move the remaining direct accesses in user programs behind LIBGFX and add a check that
keeps them there.

**Tech Stack:** C (the `compiler/` C99 subset) for the kernel, LIBGFX and C programs, HolyC32 for
the GUI and tools, POSIX sh and jq for the suites, make.

**Spec:** [ADR 0038](../../adr/0038-graphics-v2-contract.md) (§7 Software, Consequences "Kernel"),
[ADR 0028](../../adr/0028-gui-session-support.md) (§3 and Amendment 1 A3, A4),
[kernel ABI v6](../../../spec/abi/kernel-v6.md) (§BlitWait, §The Blitter interrupt, §Graphics task
end, §Lending the screen and its subsections, §Console switching, §The scene lease),
[kernel ABI v8](../../../spec/abi/kernel-v8.md), [LIBGFX v3](../../../spec/abi/libgfx-v3.md)
(§The queue "Waiting", §Pane and scene sessions) and
[its frame builder](../../../spec/abi/libgfx-v3-frames.md) (§VRAM map, §Committing a frame
"Release", §Sharing the set), [peripherals v14](../../../spec/devices/mmio-v14.md) (§Stopping,
§Interrupts, §V1 registers "Sequencer"), [bus memory v9](../../../spec/bus/memory-v9.md),
[command-list ISA v1](../../../spec/graphics/command-list-v1.md) (§Descriptors, §Transfers, §Frame
cost). Master plan: [Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on
[Stage 6](2026-12-10-graphics-v2-stage6-hosts.md) (the `--graphics v2` options) and
[Stage 7](2026-12-10-graphics-v2-stage7-libgfx.md) (`cons32_gfx2.h`, `gfx2_heap_base`,
`gfx2_heap_bytes`, `gfx2_residency_reset`, `gfx2_set_init`, `cons32-gfxdiff`, `GRAPHICS_ARGS`).

## Rulings

Every row is a decision this plan makes because no specification does. Task 1 writes each into
kernel ABI v9, where the owner can correct it before Task 2 starts.

> **Owner decisions, 2026-12-11.** This plan is to be rewritten after Stage 7 and the V2 library design; until then these override the table below.
> - **K1** accepted.
> - **K2** replaced: on V2, `BlitWait` is a real compatibility wait for the device to be quiet (no commit pending or validating, the last frame published), using K5's bounded settle, and BUSY with interrupts off. It does not return 0 at once.
> - **K3** replaced: the device gains interrupt source 10, FRAME_PUBLISHED, raised when a flip completes (publication). The kernel enables it and wakes graphics waiters on it. A hardware change (peripherals v14 and the C17 model) and an ADR 0038 amendment, done before Stage 8.
> - **K6, K7, K8, K10 and most of K14** replaced: the kernel saves no graphics pages or banks for a V2 hold. A hold changes the graphics epoch and sends the event; a resume publishes the bind frame. The V1 library restores a V1-style program itself (a log of its raster drawing and RAM copies of its uploads, replayed after the epoch changes); the V2 library reports uploaded resources lost (ADR 0038 §10).
> - **K4, K5, K9, K11 to K13 and K15 to K21** accepted as written.

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| K1 | The kernel does not call LIBGFX, which is a user library built on kernel exports. "Behind LIBGFX" for the kernel means behind one device layer, `kernel/gfx_device*`, which follows the frame builder's VRAM map and working-set contract. One kernel image serves both devices and binds at boot from SYSTEM_FEATURES bit 3 | If the owner wants shared code, LIBGFX's commit and list builder must be split into a part the kernel can link |
| K2 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* `BlitWait` on a V2 machine returns 0 at once and reads no register: there is no Blitter state, as sequencer WAIT mode 3 is always true. The kernel's own waits for "the engines are quiet" become `gfx_device_settle` | A program that used `BlitWait` to pace drawing spins; LIBGFX v3 already tells programs to use `gfx_frame_wait` |
| K3 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* The kernel enables the same sources on both devices, so ENABLE is `E7` after boot. Source 7 is enabled and never rises on V2. Source 9, FRAME_START, is never enabled: LIBGFX paces on `WaitFrame` (ruling G12), and its PENDING bit may stay set | A frame start is noticed up to one blank late; adding a wait on source 9 later is one handler and one export |
| K4 | The V2 release writes GRAPHICS_RELEASE, GLYPH_CONTROL 0 and the reset region table, and restores the seven display registers. It writes no Blitter or queue register. It does not wait: a frame in flight completes and is published on its own | The next owner's `gfx_open` waits for IDLE itself, as the frame builder already requires |
| K5 | `gfx_device_settle` on V2 waits, a frame at a time, until the frame state is IDLE, the commit state is not VALIDATING and the upload state is IDLE. The bound is 64 vertical blanks, `FRAME_COST_MAX` plus the publication. Past it the wait is logged once and goes on, as the sequencer drain wait does | A stuck device hangs the hold worker instead of the borrower |
| K6 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* A V2 hold saves in RAM pool runs, by CPU copy: the scene palette (1,024 bytes), the four Copper banks (32,768), the working descriptor bank (16,384), the working list bank (4,096), the glyph map (49,152), glyph RAM (32,768), the raster palette (1,024) and the region table (256): 137,472 bytes. It keeps eleven register words: the five presentation registers, the three glyph registers, DISPLAY_COPPER, MODE and RASTER | A memory the borrower can write and the list misses comes back changed |
| K7 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* A V2 hold saves in VRAM, by `COPY` transfers into the kernel reserve `600000–7FFFFF`: both raster pages of the borrower's RASTER mode (2 × 786,432 bytes for 1024 × 768, 2 × 307,200 for 640 × 480), the tile store (262,144) and the map store (65,536). That is 1,900,544 or 942,080 bytes of the reserve's 2,097,152 | See K8 |
| K8 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* The reserve therefore holds one 1024 × 768 hold or two 640 × 480 holds. A hold that does not fit takes the existing no-space path: the borrower is ended and the lender gets the no-space event. V1 keeps up to four holds | The GUI keeps fewer held programs on V2 than on V1. The fix is a larger reserve, which is an amendment to frame-builder ruling F1 and moves the asset heap |
| K9 | Not saved on V2: the scene pages (V1 does not save its scene buffers either), both staging areas (scratch, free once the device is stopped), TRAM, the asset heap, and the raster pair of the other mode. A held program in list mode finds its assets intact unless another program allocated assets meanwhile | A list-mode program that is held can lose assets; nothing in the system uses list mode yet |
| K10 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* The bitmap heap is not copied either, because it does not fit beside K7. It is divided into four partitions of 262,144 bytes at `500000`, `540000`, `580000` and `5C0000`, each at least V1's whole scratch. `GraphicsPartition()` gives the caller's: 0 for an owner that did not borrow, and the lowest free of 1 to 3 for a borrower, kept while it borrows or is held. A borrow with no partition free returns -6. This amends the frame builder's VRAM map | A program gets 256 KiB of bitmaps instead of 1 MiB. Copying the heap instead needs a reserve of 3 MiB a hold |
| K11 | TRAM is not saved. `GraphicsEpoch()` returns a count that the kernel increments at every change of the graphics owner: a first claim, a borrow, a hold, a resume, a return and an owner's end. LIBGFX's V2 driver reads it inside each commit span and each scene submit, and on a change calls `gfx2_residency_reset` | A scene samples another program's tiles for one frame |
| K12 | A task that receives the screen without a working set the kernel kept for it finds the working set zero: the kernel zeroes both working banks at a borrow, at a hold and at a return to the lender. A resumed borrower finds its own banks restored. LIBGFX tells the two apart after an epoch change by frame-descriptor word 5: zero means the set was lost, so it runs `gfx2_set_init`, rewrites its programs and drops the open batch | A lender's drawing recorded since its last flush is lost at a handover. Kernel v6 already makes a lender redraw after the held and returned events |
| K13 | The kernel builds its own command lists only while it is the sole writer: after the release and the settle, with the borrower held or not yet started and the lender not yet the owner. A kernel list has a frame descriptor with no valid pair, so it changes no display binding and may read and write any VRAM page as a plain surface | None; nothing else can commit in that window |
| K14 | *Replaced by [kernel v9](../../../spec/abi/kernel-v9.md#rulings) (owner, 2026-12-11).* The pages are saved by logical role: the front index is read from GFX_STATUS at the hold, and at the resume the saved front page is copied to whichever physical page the current front index names. The resume then publishes one bind frame: an empty list whose frame descriptor names the raster pair of the borrower's RASTER mode and the scene pair, both valid, no flips, with the SCENE_SIZE of the borrower's saved slot 0, or 640 × 480 if that is zero | Without the bind frame a borrower of the other raster mode shows the lender's pages until its next present |
| K15 | Work in flight at a V2 hold: a frame that is running completes and is published before the save; a commit that has not started is discarded by the release and nothing re-arms it. The program's `gfx_frame_wait` for it returns `CONS32_DEVICE_CONFLICT` or, if later commits passed its stamp, OK. This is V1's rule for a cancelled queue | A held program may believe a discarded frame was shown; it redraws on its next frame as on V1 |
| K16 | The scene lease keeps its three calls and its rules. On V2 "a return writes no register" also means the kernel writes no bank: the lessee's scene part stays as it is, and the owner disarms it, as the frame builder states. A lease still ends at a borrow, a hold and a resume, and the epoch change tells both sessions | None beyond K11 |
| K17 | `SeqOpen` on a V2 machine returns -4 for a configuration that claims graphics scratch, and the device refuses the retired endpoints itself. The lending rules for sequencer jobs are unchanged | A job that named scratch fails at open instead of at its first beat |
| K18 | LIBGFX gains two read calls in shared code, `gfx_font_read` and `gfx_glyph_read`, because two programs read Font RAM and glyph RAM to build fonts and LIBGFX has no call for it. They work in any session and on both devices | Two more exports; the alternative is a second copy of the system font in each program |
| K19 | The value macros that programs pass to LIBGFX (`CONS32_BG_CTRL`, `CONS32_SPRITE_SIZE`, `CONS32_SPRITE_CTRL`, `CONS32_PACK_XY`, `CONS32_COPPER_MOVE` and the Copper target codes) move to a new header, `cons32_gfx_values.h`, which `cons32_gfx.h`, `cons32.h` and `cons32_copper_blitter.h` include. A program then needs no device header | A program that included only `cons32.h` for them keeps compiling |
| K20 | Bare-metal images and V1 device fixtures are not system software and cannot use LIBGFX, which needs the kernel. They stay as they are, run on the V1 selection only, and are listed in `scripts/graphics-v1-only.txt` for removal at the cut-over. The text plane (MODE, CURSOR, Text RAM, Font RAM writes by the kernel's consoles) is not a graphics access | The cut-over deletes more files than "about eight" |
| K21 | The V2 runs of the kernel-level suites are make targets with a `-v2` suffix that pass `GRAPHICS_ARGS`, as in Stage 7. Those that measure under 60 seconds join `make test`; the rest join `make test-slow` | `make test` grows; the split is by measurement |

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite). Do not run `make test-selfhost`.
- Kernel and guest code is C99 inside the `compiler/` subset, or HolyC32: no floating point, no `long long`, no VLAs.
- One kernel image, `build/kernel.c32n`, boots on both selections. No build flag selects a device.
- On a V2 machine no kernel path reads or writes a retired address: nothing in `F0000000–F004AFFF`, `F0100000–F0251FFF` or `F0265000–F026FFFF`, and none of the offsets `000`, `004`, `00C`, `014–024`, `040–07C`, `094`, `098`, `0A4–0AC`, `0B4`, `0B8`, `0C0–0EC`, `100–110` of `F005C000`. A kernel access that the device refuses is a kernel trap.
- SYSTEM_FEATURES is `F005E018`; bit 3 (value 8) is the V2 device. GRAPHICS_RELEASE is `F005C0B0`. GFX_CONTROL is `F005C304` (bit 0 STOP, bit 1 ONCE), GFX_STATUS `F005C308` (frame state bits 1:0, commit state bits 5:4, raster front bit 12, scene front bit 13), COMMIT `F005C30C`, FRAME_PUBLISHED `F005C324`, UPLOAD_STATUS `F005C34C`.
- Working banks: descriptors `F0260000`, 16,384 bytes; list `F0264000`, 4,096 bytes. `BANK_COPY_EDGES` is 5,120. `FRAME_COST_MAX` is 16,000,000 edges, 60 vertical blanks.
- VRAM map: raster pairs `000000`/`0C0000` (1024) and `220000`/`2E0000` (640); scene pages `180000` and `1CB000`; tile store `3A0000`, 262,144 bytes; map store `3E0000`, 65,536 bytes; bitmap partitions `500000`, `540000`, `580000`, `5C0000`, 262,144 bytes each; kernel reserve `600000–7FFFFF`, 2,097,152 bytes.
- A V2 hold: 137,472 bytes of RAM runs and 1,900,544 (1024) or 942,080 (640) bytes of the reserve.
- The V2 save list of a 1024 hold is one frame of four `COPY` transfers whose cost is 4,295,365 edges: 64 + (2 × 1,579,041 + 526,369 + 131,617 + 1) + 4,096 + 3,801,088 / 8. It is published at the 17th vertical blank after its start.
- Kernel result codes keep their values: -1 not found, -4 invalid, -5 I/O, -6 busy, -7 no slot.

## Review Focus

1. The V1 kernel is unchanged: on the V1 selection `test-kernel`, `test-lend`, `test-console-switch`, `test-scene-lease`, `test-vcon`, `test-pixels` and `test-gui` pass with no edit to their expectations, and ENABLE still reads `E7` (every task).
2. No kernel path touches a retired address on V2: the V2 kernel suites boot, lend, hold, resume, switch consoles and end tasks without a kernel trap (Tasks 2, 5 and 6).
3. A hold and a resume are exact for what K6 and K7 list: the composed frame after `GraphicsResume` equals the frame before the hold, with the lender having overwritten both raster pages, the tile store, the map store, the palettes and the glyph plane in between, whichever way the front index ended (Task 5).
4. The kernel never commits a list while another writer exists, and never leaves its own list behind: after a save and after a restore the working set is zero or the borrower's, byte for byte (Tasks 4 and 5).
5. The access check fails on a new direct access: adding `*CONS32_VIDEO_RASTER` to a file under `system/gui` makes `make check` fail and name the file and line (Task 8).

---

### Task 1: Kernel ABI v9 and the specification deltas (no code)

**Files:**
- Create: `spec/abi/kernel-v9.md`
- Modify: `spec/abi/libgfx-v3-frames.md` (§VRAM map: the bitmap heap row becomes four partitions, ruling F1 amended by K10; §Residency: the table is also emptied on an epoch change; §Committing a frame: the K12 rule after "Release"), `spec/abi/libgfx-v3.md` (§New calls: `gfx_font_read`, `gfx_glyph_read`; §The queue: `BlitWait` returns 0 on V2; item 13 of "What callers observe" gains the partition size), `docs/adr/0028-gui-session-support.md` (Amendment 3: the save list on a V2 machine, pointing at kernel v9), `spec/abi/kernel-v6.md` (one line under §The save list pointing at v9 for V2 machines)

**Interfaces:**
- Produces, as specified text that the later tasks implement:
  `U32 GraphicsEpoch(void)` and `U32 GraphicsPartition(void)`, appended after the last kernel v8 export so no earlier shim moves;
  `Cons32DeviceStatus gfx_font_read(uint32_t first, uint8_t *rows, uint32_t glyphs);`
  `Cons32DeviceStatus gfx_glyph_read(uint32_t offset, uint8_t *bytes, uint32_t length);`
- Kernel v9 has these sections, each stating the V1 rule it replaces and marking its rulings: **Detection** (K1); **Interrupts** (K3: the ENABLE value, sources 7 and 9); **BlitWait** (K2); **Graphics task end** (K4, and that the working set is left as it is); **Borrowing** (the six steps of kernel v6 with the V2 step 3, 4 and 5: the release, the settle, the zero working set, the reset regions and the glyph plane off); **The hold** and **GraphicsResume** (K5, K13, K14, K15, with the step order of Task 5); **The save list** (K6, K7, K9, in a table of memory, address, bytes and where it is kept); **The reserve** (K8); **The bitmap partitions** (K10); **The epoch** (K11, K12); **Arbitration of the working set** (who may write which words and slots and who may write COMMIT in each state: owner alone, owner with a lessee, kernel during a save or restore, nobody while lent away); **The scene lease** (K16); **The sequencer** (K17); **Console switching** (MODE, RASTER and the palette are kept registers, so kernel v6's rules hold unchanged; a text console over a V2 owner shows text and stops nothing); **Exports**; **Rulings**.

- [ ] Write `spec/abi/kernel-v9.md` with status "Draft" and every ruling K1 to K21 in its Rulings table with the cost column of this plan.
- [ ] Check the numbers against the specifications they come from: the 137,472 bytes against [bus memory v9](../../../spec/bus/memory-v9.md)'s block-RAM table; 1,900,544 and 942,080 against the frame builder's VRAM map; the 4,295,365-edge cost against the transfer and frame cost formulas of the command-list ISA. Correct this plan's Global Constraints in the same commit if a figure is wrong.
- [ ] Write the four deltas. Each amended ruling keeps its letter and gains "amended by kernel v9 K…".
- [ ] `make check` passes (specifications are exempt from the size limits; links must resolve); commit. Offer the draft to the owner before Task 2, and record any corrected ruling in the tables of the spec and of this plan.

### Task 2: The kernel's device layer

**Files:**
- Create: `kernel/gfx_device.h`, `kernel/gfx_device.c` (detection and dispatch), `kernel/gfx_device_v1.c` (today's register writes, moved), `kernel/gfx_device_v2.c`, `kernel/test/gfx_device_test.c`
- Modify: `kernel/main.c` (call `gfx_device_init` before the scheduler starts), `kernel/graphics.c`, `kernel/graphics_hold.c`, `kernel/graphics_lend.c`, `kernel/graphics_resume.c` (every `CONS32_BLIT_*`, `CONS32_GRAPHICS_RELEASE` and `BlitWait` use becomes a layer call), `kernel/graphics_save.c` (`save_settle` calls `gfx_device_settle`), `kernel/timing/events.c` (`BlitWait`, K2), `kernel/seq_open.c` (K17), `kernel/test/main_test.c` (register the test; V1-only tests skip on V2), `Makefile` (kernel sources; `test-kernel-v2`)

**Interfaces:**
- Consumes: `cons32_gfx2.h` (Stage 7 ruling L2).
- Produces:
  `extern bool gfx_device_v2;`
  `void gfx_device_init(void);` (reads SYSTEM_FEATURES once);
  `void gfx_device_release(void);` (V1: GRAPHICS_RELEASE and BLIT_QUEUE_CONTROL 0. V2: GRAPHICS_RELEASE);
  `void gfx_device_start(void);` (a borrower's start. V1: BLIT_MODE 0 and BLIT_QUEUE_CONTROL 0. V2: nothing; the caller still resets the regions and the glyph plane);
  `bool gfx_device_quiet(void);` (V1: BLIT_STATUS BUSY clear. V2: frame state IDLE, commit state not VALIDATING, upload state IDLE);
  `void gfx_device_settle(void);` (V1: today's `save_settle` body. V2: K5; called without the lock);
  `#define GFX_SETTLE_FRAMES 64u`.
- `BlitWait` on V2 returns 0 before it takes the lock or reads a register.

- [ ] Test `detect` (in-kernel): on a V1 machine `gfx_device_v2` is false; on a V2 machine true. ENABLE reads `E7` on both.
- [ ] Test `boot_v2` (`test-kernel-v2`): `build/kernel-test.c32n` runs its suite on `cons32-monitor --graphics v2` with no kernel trap; the tests that drive V1 registers (`blit_queue_test`, `blit_wait_test`, the V1 halves of `graphics_test`) report `skipped on V2` and the count of skipped tests is printed.
- [ ] Test `blitwait_v2`: `BlitWait()` returns 0 within the call, with the idle task and with an ordinary task, while a V2 frame is RUNNING.
- [ ] Test `release_v2`: after a task that owns graphics ends on a V2 machine, GFX_CONTROL bit 0 is set, GLYPH_CONTROL is 0, region 0 is the 1024 × 768 identity, the seven display registers are the console's, and the next `GraphicsAcquire` returns 0.
- [ ] Test `settle_v2`: with a frame of cost 600,000 edges running, `gfx_device_settle` returns after its publication (FRAME_PUBLISHED advanced by 1) and not before; with the device stopped it returns after one `WaitFrame`.
- [ ] Test `seq_scratch_v2`: `SeqOpen` with `scratch_bytes` 4,096 and graphics authority returns -4 on V2 and what it returns today on V1.
- [ ] Test `v1_unchanged`: `make test-kernel test-lend test-console-switch test-scene-lease` pass unedited.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 3: The epoch and the bitmap partitions

**Files:**
- Create: `kernel/graphics_epoch.c` (the counter, the partition table, the two exports)
- Modify: `kernel/graphics.c` (`graphics_set_owner` increments the epoch), `kernel/graphics_lend.c` and `graphics_hold.c` (a borrower takes a partition at the borrow and gives it back at its end, not at a hold), `kernel/exports.c`, `kernel/include/kernel.h`, `kernel/graphics_lend.h`, `system/libgfx/v2_blit.c` (`gfx2_heap_base`, `gfx2_heap_bytes`), `system/libgfx/v2_commit.c` and `v2_scene.c` (the epoch check, K11 and K12), `system/libgfx/v2_internal.h` (`Gfx2State.epoch`)
- Test: `kernel/test/graphics_epoch_test.c`, `tests/integration/kernel/libgfx-v2/epoch.c`

**Interfaces:**
- Produces (kernel): `uint32_t GraphicsEpoch(void);` (one word read without the lock, as `SceneLessee`); `uint32_t GraphicsPartition(void);` (0 to 3 for the caller; 0 for a task with no claim); `void graphics_epoch_bump(void);` `int32_t partition_take(Task *task);` (1 to 3, or -6) `void partition_give(Task *task);`
- Produces (LIBGFX): `gfx2_heap_base()` returns `0x500000 + 0x40000 × GraphicsPartition()` and `gfx2_heap_bytes()` 262,144; `void gfx2_epoch_check(void);`, called first in each commit span and each scene submit.
- Both exports exist on a V1 machine too: the epoch counts the same events and the partition is always 0. The V1 driver ignores both.

- [ ] Test `epoch_counts` (in-kernel, both devices): the epoch rises by 1 at a first `GraphicsAcquire`, at a borrow, at a hold, at a `GraphicsResume`, at a borrower's end and at an owner's end, and by 0 at a `SceneLease`, a `SceneReturn` and a console switch.
- [ ] Test `partitions` (in-kernel, V2): an owner reads partition 0; three borrowers in turn (each held before the next borrows) read 1, 2 and 3; a fourth borrow returns -6; after the borrower with partition 2 ends, the next borrower reads 2. On V1 every task reads 0 and the fourth borrow is not refused for a partition.
- [ ] Test `heap_partition` (guest, V2): a borrower's first `gfx_bitmap_alloc` of 4,096 bytes lands at VRAM `540000`: after a fill of colour 9 into the bitmap and a present, a snapshot saved by `cons32-monitor --save` holds byte 9 at VRAM offset `540000`, and the lender's bitmap at `500000` is unchanged; an allocation of 262,148 bytes returns `CONS32_DEVICE_NO_SPACE`.
- [ ] Test `epoch_resets_residency` (guest, V2): a lessee's scene is resident; the owner's screen is borrowed and returned; the lessee leases again and its next scene's frame carries `LOAD`s again (FRAME_COST equals the first scene's, not the lower resident cost).
- [ ] Test `lost_set_reinit` (guest, V2): after the kernel zeroes the working set at a handover, the lender's next `gfx_present` returns OK and publishes; its `gfx_frame_wait` on a fence issued before the handover returns `CONS32_DEVICE_CONFLICT`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: The reserve and the kernel's copy frames

**Files:**
- Create: `kernel/graphics_vram.c` (the reserve's extents), `kernel/graphics_list.c` (building and running a kernel list), `kernel/test/graphics_vram_test.c`
- Modify: `kernel/graphics_lend.h` (the declarations; `GraphicsHold` gains `uint32_t vram[4]`, `vram_bytes[4]`, `front` and `mode`), `kernel/gfx_device_v2.c`

**Interfaces:**
- Consumes: Task 2; `WaitFrame`, the kernel lock.
- Produces:
  `uint32_t vram_take(uint32_t bytes);` (a word-aligned VRAM address inside `600000–7FFFFF`, first fit over at most 8 extents, or 0) `void vram_give(uint32_t address, uint32_t bytes);`
  `typedef struct { uint32_t from, to, bytes; } VramCopy;`
  `void kernel_set_zero(void);` (zeroes both working banks in steps under the lock);
  `bool kernel_copy_frame(const VramCopy *copies, uint32_t count, GraphicsHold *h);` (at most 4 copies: zeroes the working set, writes one 8 bpp VRAM surface pair and one transfer descriptor for each copy, 1,024 bytes a row, and a list of `COPY`s and `END`; commits with STOP and ONCE; waits out the copy window; clears STOP on PENDING; waits for the publication; zeroes the working set again. False when `h` is abandoned before the COMMIT, or when the commit is REFUSED, which also adds the bytes' words to `h->refused`);
  `bool kernel_bind_frame(uint32_t raster_mode, uint32_t scene_size, GraphicsHold *h);` (K14).
- A copy of n bytes is a surface of width 1,024 and height `n / 1,024`; every K7 size is a multiple of 1,024 except 307,200, which is 640 × 480 with stride 640.

The in-kernel tests run on a V2 machine. The CPU cannot read VRAM, so a test shows a result by
committing a list of its own that copies the bytes in question to the raster back page and flips,
and the host script checks the exported frame.

- [ ] Test `reserve_extents`: `vram_take(1900544)` returns `600000`; a second `vram_take(942080)` returns 0; after `vram_give` two `vram_take(942080)` return `600000` and `6E6000`; a third returns 0; giving back the first and taking 262,144 returns `600000`.
- [ ] Test `copy_frame_cost`: the four copies of a 1024 hold make COMMIT_COST 4,295,365, COMMIT_REFUSALS stays 0, and the frame is published 17 vertical blanks after it starts.
- [ ] Test `copy_frame_bytes`: a raster page with a known pattern (a `FILL` of colour 7 at (10, 20), 30 × 40, drawn by the test's own list) copied to `600000` and back to the other raster page composes with the same rectangle at (10, 20), and pixel (9, 20) is palette entry 0.
- [ ] Test `set_left_zero`: after `kernel_copy_frame` both working banks read zero through the bus, GFX_CONTROL reads 1 and the frame state is IDLE.
- [ ] Test `abandoned_before_commit`: with `h->abandoned` set, `kernel_copy_frame` returns false and COMMIT_SEQ does not change.
- [ ] Test `bind_frame`: after `kernel_bind_frame(0, 0x01E00280, h)` on a machine whose latched raster pair was the 1024 pair, the host's `video_inspect` shows `.v2.raster_page` of `220000` or `2E0000` by the front index, and the front index unchanged.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: The hold and the resume on V2

**Files:**
- Create: `kernel/graphics_save_v2.c` (the K6 memories and registers; `save_vram`, `restore_vram`)
- Modify: `kernel/graphics_save.c` (the tables and `save_memories`, `save_capture_registers`, `save_restore_registers`, `save_take_runs` choose by `gfx_device_v2`; V1 code is not edited beyond that dispatch), `kernel/graphics_hold.c`, `kernel/graphics_resume.c`, `kernel/graphics_worker.c` (the V2 step order; `save_pages` and `restore_pages` are V1 only), `kernel/graphics_lend.h` (`HOLD_MEMORIES_V2` 8, `HOLD_REGISTERS_V2` 11), `tests/integration/kernel/lend.sh` (an optional graphics argument), `tests/kernel/programs/lender.c` (ported off the V1 registers it reads: LIBGFX calls and `gfx_frame_status` in their place), `Makefile` (`test-lend-v2`)
- Test: `kernel/test/graphics_hold_v2_test.c`, `tests/integration/kernel/lend.sh`

**Interfaces:**
- Consumes: Tasks 2, 3 and 4; `save_copy`, `save_run`, `group_hold`, `lend_restore_lender` (unchanged).
- Produces: `bool save_vram(GraphicsHold *h);` `bool restore_vram(GraphicsHold *h);`
- The hold on V2, in the save task: (1) capture the eleven register words, RASTER's mode and the raster front index; (2) release and `gfx_device_settle`; (3) take the RAM runs and the reserve extents, all or none, else the no-space path; (4) CPU-copy the K6 memories, the working banks among them; (5) `kernel_copy_frame` of the K7 list, front page first; (6) the working set is zero, the lender's seven registers are restored, the epoch rises and the held event is queued.
- The resume on V2, in the caller's time: (1) release and settle; (2) CPU-copy the K6 memories back, except the two working banks; (3) `kernel_copy_frame` back, the saved front page to the page the current front index names; (4) `kernel_bind_frame`; (5) copy the two working banks back; (6) the register words, then ownership, the epoch, the lent event and the hold's tasks, as on V1; (7) give the reserve extents and the RAM runs back.

- [ ] Test `hold_sizes` (in-kernel, V2): a 1024 borrower's hold takes 137,472 bytes in eight RAM runs (36 pool pages of 4,096 bytes: 1, 8, 4, 1, 12, 8, 1 and 1) and 1,900,544 bytes of the reserve; a 640 borrower's takes 942,080.
- [ ] Test `hold_resume_exact` (`lend.sh` with the V2 options): the borrower draws a pattern on both pages of a buffered 1024 session (two presents), uploads tiles and a map, sets palettes, glyph cells and a Display Copper list, and shows a scene; the script records `frame_read` samples at eight fixed 64 × 64 rectangles; the hold key holds it; the lender fills both of its raster pages, uploads other tiles and a map, sets other palettes and glyph cells, and presents an odd number of times; `GraphicsResume` returns 0; the eight samples are equal to the recorded ones; the borrower's next present and its next scene, drawn without re-uploading, give the frames a run without a hold gives (compared with `cons32-gfxdiff --self` against a build of the program that is never held).
- [ ] Test `hold_resume_even`: the same with the lender presenting an even number of times, so the front index is as it was.
- [ ] Test `hold_640_twice`: two 640 × 480 borrowers are held at once and each resumes exactly; a third hold ends its borrower with the no-space event `0901xx02` and frees nothing of the other two.
- [ ] Test `hold_1024_second`: with one 1024 hold kept, a second borrower's hold takes the no-space path (K8), and the first still resumes exactly.
- [ ] Test `discarded_commit`: a borrower held between its COMMIT and its frame's start resumes with COMMIT state NONE; its `gfx_present` after the resume returns OK and shows the frame it redraws.
- [ ] Test `killed_during_resume`: a borrower killed while `kernel_copy_frame` runs leaves the caller with -4, its display back, the working set zero and the reserve extents free.
- [ ] Test `refused_copy`: with `save_test_lose` set, the hold ends the borrower as on V1, and a resume returns -5 with the borrower still held.
- [ ] Test `v1_lend_unchanged`: `make test-lend` and `make bench-lend` behave as before on V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 6: Borrowing, task end, console switching and the scene lease on V2

**Files:**
- Modify: `kernel/graphics_lend.c` (the V2 borrow: release, settle, `kernel_set_zero`, the borrower's start), `kernel/graphics.c` (task end, K4; a return to the lender zeroes the working set in windowed steps), `kernel/scene_lease.c` (comments only, unless a test shows a V1 register in its path), `tests/integration/kernel/console_switch.sh` and `scene_lease.sh` (optional graphics argument), `Makefile` (`test-console-switch-v2`; `test-scene-lease-v2` gains the lend case)
- Test: `kernel/test/graphics_lend_v2_test.c`, the two scripts

**Interfaces:**
- Consumes: Tasks 2 to 5.
- The borrow on V2 keeps kernel v6's six steps: step 3 is `gfx_device_release`, step 4 `gfx_device_settle` and `kernel_set_zero`, step 5 the reset region table and the glyph plane off.

- [ ] Test `borrow_v2`: after a borrow both working banks read zero, GFX_CONTROL is 1, the borrower's `gfx_open` returns OK and its first present publishes; the lender's `gfx_present` meanwhile returns `CONS32_DEVICE_CONFLICT`.
- [ ] Test `return_v2`: when the borrower exits, the lender gets `0900xx03`, finds frame-descriptor word 5 zero, re-initialises (K12) and its redraw is shown; the borrower's partition is free again.
- [ ] Test `owner_end_mid_frame`: an owner killed while its frame of 600,000 edges runs leaves the device stopped after that frame's publication; the shell's text console is shown at once; the next owner's `gfx_open` returns OK.
- [ ] Test `console_switch_v2`: `console_switch.sh` on the V2 machine: Ctrl+Alt+F2 over a running V2 graphics program shows the text console, the program keeps committing frames (FRAME_STARTED rises), and Ctrl+Alt+F12 shows its picture again, equal to the picture a run without the switch shows.
- [ ] Test `lease_across_lend`: a lessee holds the scene part; the owner's screen is borrowed; `SceneLessee()` reads 0; the lessee's `gfx_scene_submit` returns `CONS32_DEVICE_CONFLICT`; after the return and a new `SceneLease` its scene is shown.
- [ ] Test `v1_unchanged`: `make test-console-switch test-scene-lease test-vcon test-pixels` pass unedited on V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 7: The remaining user files behind LIBGFX

**Files:**
- Create: `compiler/runtime/include/cons32_gfx_values.h` (K19), `system/libgfx/font_read.c` (K18)
- Modify: `compiler/runtime/include/cons32.h`, `cons32_copper_blitter.h`, `cons32_gfx.h` (include the values header; the two prototypes), `Makefile` (`LIBGFX_NAMES`), and the programs:
  - `examples/lisp/robo-maze/button.c`: its read of `CONS32_GLYPH_RAM` becomes `gfx_glyph_read`; drop `<cons32.h>`.
  - `system/gui/look.HC`: its read of `CONS32_FONT_RAM` becomes `gfx_font_read`.
  - `examples/lisp/robo-maze/title-art.c`, `system/graphics/copper.c`, `system/graphics/logo.c`: no access remains; they include `<cons32.h>` only for value macros, so the include goes.
  - `examples/graphics/guest/desktop.c`: its read of `CONS32_VIDEO_FRAME` becomes `gfx_wait_frame`.
  - `examples/graphics/guest/prepared.c`: `CONS32_PRESENT_ORIGIN`, `CONS32_SCENE_PALETTE` and `CONS32_VIDEO_FRAME` become `gfx_scene_compose`, `gfx_scene_palette_get` and `gfx_wait_frame`; the prepared tile upload that names `CONS32_TILE_RAM` runs only when `gfx_caps` reports the V1 driver.
  - `tests/kernel/programs/screen.c`, `vcon.c`, `lispgc.c`: a FRAME read becomes `WaitFrame`'s return value.
- Test: `tests/integration/kernel/libgfx/text.c` (extend), the suites that run the programs

**Interfaces:**
- Produces:
  `Cons32DeviceStatus gfx_font_read(uint32_t first, uint8_t *rows, uint32_t glyphs);` copies `16 × glyphs` bytes of Font RAM from glyph `first`; `CONS32_DEVICE_INVALID` when `first + glyphs` passes 256, `glyphs` is 0 or the pointer is NULL;
  `Cons32DeviceStatus gfx_glyph_read(uint32_t offset, uint8_t *bytes, uint32_t length);` copies glyph RAM bytes; `CONS32_DEVICE_INVALID` when `offset + length` passes 32,768 or `length` is 0.
  Neither needs a session or a claim, and neither binds a driver.

- [ ] Test `font_read`: glyph 65's 16 rows equal the bytes of `build/font8x16.bin` at offset 1,040; `gfx_font_read(255, rows, 2)` returns `CONS32_DEVICE_INVALID` and leaves `rows`.
- [ ] Test `glyph_read`: after `gfx_glyph_load` of 32 known bytes at glyph 4, `gfx_glyph_read(64, bytes, 32)` returns them; offset 32,767 with length 2 is invalid.
- [ ] Test `programs_unchanged_v1`: `make test-gui test-robo-maze test-copper-blitter test-gfx-demos test-libgfx` pass on V1 with no expectation edited, and the GUI's large-font frame and Robo Maze's button row are pixel-equal to the frames before the port (compare `frame_read` samples recorded before the change).
- [ ] Test `programs_identity_v2`: the GUI's first frame with the large theme, and Robo Maze's title screen, are identity checkpoints under `cons32-gfxdiff`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 8: The access check and the V1-only list

**Files:**
- Create: `scripts/check-graphics-access.sh`, `scripts/graphics-v1-only.txt`
- Modify: `Makefile` (`check` runs the script after `check-structure.sh`), `docs/coding-standard.md` (one bullet under "CONS-32 software in C and HolyC32": graphics hardware is reached only through LIBGFX)

**Interfaces:**
- The script fails, naming file and line, when a C, header or HolyC32 file under `kernel`, `system`, `examples`, `compiler/runtime`, `boot` or `tests` names a graphics device symbol and is in none of the three allowed sets.
- Graphics device symbols: `CONS32_FRAMEBUFFER`, `CONS32_HIRES_FRAMEBUFFER`, `CONS32_TILE_RAM`, `CONS32_MAP(`, `CONS32_SPRITE(`, `CONS32_SCENE_PALETTE`, `CONS32_PALETTE`, `CONS32_VIDEO_*`, `CONS32_BG_CONTROL`, `CONS32_BG_SCROLL`, `CONS32_BG1_MATRIX`, `CONS32_BG1_REF_*`, `CONS32_PRESENT_*`, `CONS32_GLYPH_CONTROL`, `CONS32_GLYPH_FONT`, `CONS32_GLYPH_ORIGIN`, `CONS32_GLYPH_MAP`, `CONS32_GLYPH_RAM`, `CONS32_SCENE_COPPER*`, `CONS32_DISPLAY_COPPER*`, `CONS32_RASTER_BUFFER_*`, `CONS32_RASTER_FLIP*`, `CONS32_GRAPHICS_RELEASE`, the `CONS32_BLIT_*` register pointers, `CONS32_REGION(`, `CONS32_GFX2_*`, and a literal address in `F0000000–F004AFFF`, `F005C000–F005CFFF` or `F0100000–F02FFFFF`. `CONS32_FONT_RAM` counts outside the kernel's console files.
- Allowed set 1, LIBGFX: `system/libgfx/`.
- Allowed set 2, the kernel's device files: `kernel/gfx_device.h`, `gfx_device.c`, `gfx_device_v1.c`, `gfx_device_v2.c`, `graphics.c` (the seven display registers, the palette and the regions), `graphics_save.c`, `graphics_save_v2.c`, `graphics_pages.c`, `graphics_vram.c`, `graphics_list.c`, `console_switch.c` (MODE, RASTER, the palette), `console.c` (the palette), `timing/events.c` (FRAME), `trap_guard.c` (the device address ranges), `boot/stage.c` (the palette), and the headers under `compiler/runtime/include`.
- Allowed set 3, `scripts/graphics-v1-only.txt`, one path a line: `examples/graphics/desktop.c`; `tests/integration/graphics/fixture.c`, `queue.c`, `blit_wait.c`, `rubber_band.c`, `glyphs.h`, `prepared_lease.c`; `tests/integration/kernel/gfx-seq/client.c`, `device-profile.c`, `libgfx/probe.h`, `libgfx/scene.c`, `libgfx/sessions.c`, `libgfx/transfers.c`; `tests/benchmarks/gfx-text.c`, `sequencer-gfx.c`, `sequencer-present.c`, `sequencer-upload.c`, `sequencer-av-data.c`, `sequencer-av-data.h`; `tests/kernel/programs/scenepane.c` and `lender.c` if a guarded V1 assert remains; every file under `kernel/test/` that drives V1 registers (`blit_queue_test.c`, `blit_wait_test.c`, `graphics_test.c`, `graphics_lend_test.c`, `graphics_lend_edge_test.c`, `graphics_hold_test.c`, `graphics_hold_wake_test.c`, `hold_filler.c`, `lend_fixture.c`, `console_switch_test.c`, `console_switch_job_test.c`, `scene_lease_test.c`, `vcon_pixels_test.c`, `vcon_rows_test.c`, `vcon_cursor_test.c`) and the new `kernel/test/gfx*_test.c` and `graphics_*_v2_test.c`; `tests/components/` and `tests/compiler/` are outside the scan. Assembly fixtures (`*.s32`) and `tools/videobench` are V1-only too and are listed in the file's header comment, since the scan covers C and HolyC32 only.
- The text plane is not scanned: `CONS32_MODE`, `CONS32_CURSOR`, `CONS32_CURSOR_STYLE` and `CONS32_TEXT_RAM` in `kernel/panic.c`, `kernel/vcon_*.c` and `compiler/runtime/console.c` (K20).

- [ ] Test `check_passes`: `make check` passes on the tree as Task 7 left it. If it names a file this plan did not list, port the file or add it to the V1-only list with a reason in the commit message.
- [ ] Test `check_catches`: a scratch copy of the tree with `*CONS32_VIDEO_RASTER = 1;` added to `system/gui/gui.HC` fails naming that file and line; with `0xF0100000` written in `examples/railball/arena.c` it fails; with the same line added to `system/libgfx/session.c` it passes. The test is a shell script under `tests/integration` run by `make test`, working on a temporary copy of the two files.
- [ ] Test `list_is_live`: the script also fails when a path in `graphics-v1-only.txt` no longer exists or no longer names a graphics symbol, so the list cannot rot.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 9: The whole system on V2

**Files:**
- Modify: `make/gui.mk` (`test-gui-v2`, `bench-gui-v2`), `Makefile` (`test-railball-v2`, `test-robo-soccer-v2`, `test-vcon-v2`, `test-pixels-v2`; `test` and `test-slow` membership by ruling K21), the `tests/integration/gui/*.sh` scripts and `tests/gui/bench.sh` (an optional graphics argument, through `GRAPHICS_ARGS`), `spec/abi/kernel-v9.md` (status and any corrected ruling), `docs/adr/0038-graphics-v2-contract.md` (under Consequences, one line each for the measured items this stage settles; no decision is reversed), `docs/research/perf-log.md`, `README.md`

**Interfaces:**
- Consumes: every earlier task and stage.

- [ ] Test `gui_v2`: the eight scripts of `test-gui` pass on the V2 machine with the oracle sizes. Where a script asserts a frame count or an edge count, the V2 run asserts the count the V2 device gives, recorded in the script beside the V1 value; no pixel expectation differs.
- [ ] Test `gui_fullscreen_v2`: the GUI lends its screen to a full-screen program, the hold key returns to the GUI, the GUI redraws, and the resume shows the program's picture again (`fullscreen.sh`).
- [ ] Test `gui_identity`: three GUI states (the empty desktop, two text panes with the command line, a scene pane with a lessee game) are identity checkpoints under `cons32-gfxdiff`.
- [ ] Test `games_v2`: `test-railball-v2` and `test-robo-soccer-v2` pass; Robo Maze's guest suite on V2 joins `make test-slow`.
- [ ] Test `minimum_machine`: the GUI boots and shows its desktop on the minimum V2 sizes; a scene pane whose game needs more TRAM than the machine has reports `CONS32_DEVICE_NO_SPACE` in its pane and the GUI keeps running.
- [ ] Measure, do not assert: `make bench-gui`, `bench-gui-v2`, `bench-lend` on both selections (the hold's save and the resume, in edges and in vertical blanks), `bench-emulator-v2`, and the GUI's present cost for one damaged 8 × 16 cell and for a full pane on V2. Log them in `docs/research/perf-log.md` with the V1 figures beside them.
- [ ] Update the specification status lines, the ADR's Consequences notes and `README.md` (how to run the GUI on V2: `cons32-desktop --graphics v2 --tram-input-kib 512 --tram-map-kib 64 --disk build/gui.img --disk-volatile build/kernel.c32n`).
- [ ] `make test`, `make test-desktop`, then `PATH="/usr/bin:$PATH" make test-all` once before the stage is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
