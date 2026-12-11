<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2: the V2 Library and the V2-only Stage 8

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make a V2 machine run the system with no V1 compatibility layer: a publication
interrupt on the device, a V2-only graphics library (`LIBG2`) with assets, raw list mode and a
retained draw list, a kernel that owns, lends, holds and resumes the screen on V2 while saving
nothing, and the system's graphics programs built on the V2 library.

**Architecture:** The device gains interrupt source 10, raised in the publication step. `LIBG2`
is a second static library in `system/libg2/`. It links six of LIBGFX's V2 driver objects as
they are built today (the working set, the commit span, fences, uploads, cost, flight) and
defines the seven host names they call, so no file of LIBGFX is edited and `build/libgfx.o`
does not change. Every device write of the library is in a span with interrupts off that first
tests ownership and the epoch, so a lender that runs on while its screen is lent writes nothing. A program keeps a linked list of raster commands and submits it every frame; the
library writes the owner part of the working set, in passes when one frame cannot hold the
list, and commits with ONCE. Text lives in a two-copy 1 bpp atlas. The kernel gets its device
layer, enables source 10, counts handovers in `GraphicsEpoch`, wakes `GraphicsWait` sleepers and
publishes a bind frame at a hold, a borrower's return and a resume; it copies no graphics memory. The library reports
`CONS32_DEVICE_LOST` after the epoch changes and the program uploads again. The GUI and
`vector.c` get a V2-library build beside their LIBGFX build.

**Tech Stack:** C17 for the hardware model, C (the `compiler/` C99 subset) for `LIBG2`, the
kernel and fixtures, HolyC32 for the GUI, Odin where a host tool changes, POSIX sh and jq for
the suites, make.

**Spec:** [The V2 library design](../specs/2026-12-11-v2-library-design.md) (all; it holds the
design rulings V1 to V16 and the owner decisions D1 to D4),
[ADR 0038](../../adr/0038-graphics-v2-contract.md) (§6, §7, §9, §10 and the proposed §11),
[peripherals v14](../../../spec/devices/mmio-v14.md) and its
[upload window](../../../spec/devices/mmio-v14-upload.md),
[command-list ISA v1](../../../spec/graphics/command-list-v1.md) (§Descriptors, §Transfers,
§Bounds, §Frame cost), [LIBGFX v3](../../../spec/abi/libgfx-v3.md) (§Uploads, §Advanced access)
and [its frame builder](../../../spec/abi/libgfx-v3-frames.md) (§VRAM map, §The working set,
§Committing a frame, §Uploads, rulings F2, F3, F8, F10),
[kernel v6](../../../spec/abi/kernel-v6.md) (§BlitWait, §Graphics task end, §Lending the screen,
§The scene lease) and [v8](../../../spec/abi/kernel-v8.md),
[snapshot format v19](../../../spec/snapshots/format-v19.md),
[ABI v22](../../../spec/abi/c-odin-v22.md). Earlier plans:
[Stage 7](2026-12-10-graphics-v2-stage7-libgfx.md) (Task 12 and rulings L1 to L17) and
[Stage 8](2026-12-10-graphics-v2-stage8-kernel.md) (the owner decisions above its K table),
which this plan replaces for V2 machines. State and streams:
[the handover](2026-12-11-graphics-v2-handover.md).

## Rulings

Rulings V1 to V16 are in the design. **Owner decisions D1 to D4 were asked before Task 2
started and accepted by the owner 2026-12-12**, as the design recommends: D1 is Task 2's names
and D4 decides what Tasks 15A to 16 build. The design's rule that a resume resets the region
table and turns the glyph plane off was accepted by the owner 2026-12-12 too. Task 1 does not
depend on them. These are the plan's own.

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| N1 | The names are owner decision D1's recommendation: `build/libg2.o`, `/SYS/LIB/LIBG2.O`, `<cons32_g2.h>`, `g2_`, `system/libg2/`, `spec/abi/libg2-v1.md`. Task 2 is the only task that would change if the owner chooses others | A rename across one directory and one header before Task 3 |
| N2 | `LIBG2` links `build/libgfx-objs/{v2_set,v2_commit,v2_fence,v2_upload,v2_cost,v2_flight}.o` and defines in `host.c` the seven names they need from elsewhere (design ruling V10), `gfx_row_transfers` and `gfx2_route_current` among them. Tasks 2 to 8, 14, 15A and 15B edit no file under `system/libgfx/`. Of the shared entry points the library calls only those the design's guarded spans allow: not `gfx2_commit`, `gfx2_upload` or `gfx2_upload_rows` | If another object is needed, its closure is checked in the task that adds it |
| N3 | `CONS32_DEVICE_LOST` is -35 in `<cons32_device.h>` and one row of `spec/abi/guest-device-v1.md`. LIBGFX does not return it in this plan | The V1 stream's restore uses the same value for its overflow fallback |
| N4 | The V2 library is tested on V2 machines by its own probes under `tests/integration/kernel/libg2/`, and against LIBGFX on a V1 machine by `cons32-gfxdiff`: an identity disk's session program reads SYSTEM_FEATURES and runs a LIBGFX twin on the V1 machine and a `LIBG2` twin on the V2 machine, which post the same checkpoints | Without the twins the draw list's pixels are checked only by absolute samples |
| N5 | Until Task 11 gives the kernel `GraphicsWait`, `host.c` maps a frame wait to `WaitFrame`. A copy-window or busy-upload wait is `TaskYield` from Task 2 on and never a vertical blank (design ruling V15). Task 14 switches the frame wait to `GraphicsWait` while a frame is in flight, reading FRAME_PUBLISHED before the frame state | The interim wakes at every blank of a long frame; the rate is the same |
| N6 | Until Task 12 gives the kernel `GraphicsEpoch` and `GraphicsOwned`, the library finds both with `SymLookup` and, when they are missing, treats the epoch as constant and loses the display by the frame builder's ruling F11 (ONCE clear, or a changed RASTER or MODE). Task 14 makes the exports required | A library built between Tasks 2 and 12 on an older kernel never reports LOST |
| N7 | Kernel ABI v9 replaces the kernel v8 interim section for V2 machines. It is written in Task 9, before any kernel code, from the owner decisions of 2026-12-11 and the design's kernel section. Stage 8 Tasks 3 to 5 (partitions, the reserve, copy frames, the V2 save) are not built | The Stage 8 plan is kept for its accepted rulings and its caller list |
| N8 | Owner decision D3's recommendation is built: `GraphicsRestores`. If the owner refuses it, Task 13 holds every borrower and the export and its test are dropped | One export and one branch in the hold |
| N9 | Owner decision D2's recommendation is built: the GUI and `vector.c` get a second build. Each program's graphics calls go behind one file for each library (`system/gui/draw_v1.HC` and `draw_v2.HC`; `vector_v1.c` and `vector_v2.c`). The V1 builds must compose the frames they compose today | If the owner wants a move in place, the `_v1` files and the V1 GUI suites on these programs are deleted instead |
| N10 | The V2 GUI draws its chrome and pixel panes as one draw list and its text on the glyph plane, as today. A pixel pane is a page-aligned asset that receives the pane's damaged rectangles. A scene pane shows "not available", and the V2 GUI never calls `SceneLease` (design ruling V14, owner decision D4) | Pixel-pane updates are published a frame later than on V1 while a frame is in flight |
| N11 | The V2 system image is `build/system-v2.img` and `build/gui-v2.img`: the V1 images with `LIBG2.O` added and the V2 builds in place of the V1 builds of the programs of N9 | Two more image targets until the cut-over |
| N12 | Make targets for V2 runs carry a `-v2` suffix or the `libg2` name and pass `GRAPHICS_ARGS`, as Stage 7 ruling L16 and Stage 8 ruling K21. Each joins `make test` when it measures under 60 seconds and `make test-slow` otherwise | `make test` grows by measurement |
| N13 | `make libgfx-baseline` copies `build/libgfx.o` to `build/baseline/libgfx.o`. Task 2 first proves that two clean builds of `build/libgfx.o` are byte-identical; if they are not, because the compiler or linker embeds a path or a time, the `libgfx_unchanged` tests compare the exported names and the text and data sections instead, and the plan says which. A task takes the baseline at its start. The baseline is taken again whenever V1-stream commits are merged into the branch | Without the determinism check a failing `cmp` proves nothing |
| N14 | "The system on V2 with no V1 layer" is the scope the design's kernel section states: boot, consoles, the GUI with text and pixel panes, pane programs, lending to a `LIBG2` program, hold and resume. Every other program that opens a LIBGFX hardware session (the design's list: the Lisp device's GFX family and its Lisp programs, `copblit.c` with `copper.c` and `logo.c`, Robo Maze, Robo Soccer, Railball, the `maze-cute` helpers, the guest examples and the LIBGFX test and benchmark fixtures) is listed in `scripts/graphics-v1-only.txt` and is not tested on V2 by this plan. Task 16's `list_is_live` keeps the list equal to a grep of the tree for `gfx_open`, `GFX-OPEN` and `GraphicsAcquire` outside the libraries and the kernel | The Lisp device's raster calls are the next caller to give a V2 build |

## Global Constraints

- **V1 is untouched.** With the V1 selection every existing suite passes with no edit to its expectations, and ENABLE reads `E7` after boot.
- **LIBGFX is untouched by the library tasks.** `cmp` of `build/libgfx.o` against the baseline of ruling N13 shows no difference for Tasks 2 to 8, 14, 15A and 15B. `make test-libgfx-identity` passes in every task, and V1's stepped edges do not grow: batch `1605 5733 4738 1764 3555`, raster copy `1512 3775 3199 3660 3272`.
- **The V1 stream works on `system/libgfx/` in parallel.** No task here edits a file there.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit. Do not run `make test-selfhost` or `make test-slow` unless the owner asks. Run `make test-desktop` when desktop code changed.
- `LIBG2`, the kernel and the fixtures are C99 inside the `compiler/` subset: no floating point, no `long long`, no VLAs.
- The library and the V2 kernel paths touch no retired address: nothing in `F0000000–F004AFFF`, `F0100000–F0251FFF` or `F0265000–F026FFFF`, and none of the offsets `000`, `004`, `00C`, `014–024`, `040–07C`, `094`, `098`, `0A4–0AC`, `0B4`, `0B8`, `0C0–0EC`, `100–110` of `F005C000`.
- Interrupts on a V2 machine: 11 sources, mask `7FF`. Source 9 FRAME_START is `0x200`, source 10 FRAME_PUBLISHED is `0x400`. ENABLE after boot is `4E7`.
- Registers, from `F005C000`: GFX_CONTROL `304` (bit 0 STOP, bit 1 ONCE), GFX_STATUS `308` (frame state bits 1:0, commit state bits 5:4), COMMIT `30C`, COMMIT_SEQ `310`, FRAME_COMMIT `31C`, FRAME_STARTED `320`, FRAME_PUBLISHED `324`, FRAME_COST `328`, UPLOAD_STATUS `34C`. FRAME is `008`, GRAPHICS_RELEASE `0B0`. SYSTEM_FEATURES is `F005E018`, bit 3 the V2 device.
- The working set: list bank `F0264000`, 1,024 words; descriptor bank `F0260000`, 256 slots of 16 words. The library writes list words 0 to 511, slots 1 to 15 and 192 to 254, its bits of slot 0 and slots 32 to 191. It has no lessee: `g2_submit` and `g2_raw_begin` return BUSY while `SceneLessee()` is not 0. `BANK_COPY_EDGES` is 5,120.
- One pass holds 510 list words, 223 transfers, 13 surfaces, 2,048 decoded commands and 8,000,000 edges. A list takes at most 8 passes and a walk at most 16,384 commands.
- A transfer costs `1 + 32 + 8 × H + 2 × T` edges and adds its VRAM bytes to the frame's memory term. An empty frame costs 4,161.
- The asset heap is VRAM `800000` to `VRAM_SIZE − 1`, first fit, 32 handles. The text atlas is two page-aligned extents, 128 bytes a row, 16 rows a line, 32 lines to a 64 KiB page.
- Uploads go in chunks of at most 1,024 bytes; OPEN results 1 and 2 are busy, 3 a library fault, 4 a lock.
- The device is *quiet* when the frame state is IDLE, the commit state is NONE or REFUSED and the upload state is IDLE. The settle bound is 64 vertical blanks.
- Kernel result codes keep their values: -1 not found, -4 invalid, -5 I/O, -6 busy, -7 no slot.

## Review Focus

1. Source 10 is exact: it rises in step 5 of the publishing tick and nowhere else, once for each increment of FRAME_PUBLISHED, and a snapshot taken on any edge resumes to the same PENDING word (Task 1).
2. No list runs twice and no command is half drawn: every commit sets STOP before COMMIT, a pass boundary never falls inside a command, and only the last pass flips (Tasks 3, 7 and 8).
3. No wait hangs and none costs a frame: every sleep in the library ends on a publication, a vertical blank or an epoch change, every loop leaves on CONFLICT, LOST or its bound, and a copy window is never waited with a vertical blank (Tasks 3, 11 and 14).
4. With interrupts off no call sleeps: each returns BUSY or completes, and a BUSY call has committed nothing (Tasks 3 to 8).
5. The kernel copies no graphics memory on a V2 machine. After every handover the working set is zero, the epoch has risen by exactly one and the display is bound to the new owner's raster pair: a hold and a return bind the lender's, a resume the borrower's, and a resumed program shows black whatever the lender left in palette entry 0, the scene or the glyph plane (Tasks 12 and 13).
6. LIBGFX and the V1 machine are as they were: `build/libgfx.o` is byte-identical across the library tasks, identity holds, and the V1 kernel and GUI suites pass unedited (every task).
7. A handover is safe at any instruction: a `LIBG2` program that loses the screen in the middle of a submit, an upload or a PENDING span writes no bank word, no VRAM byte and no GFX_CONTROL afterwards (Tasks 3, 5 and 14).

---

### Task 1: Interrupt source 10, FRAME_PUBLISHED

**Files:**
- Modify: `spec/devices/mmio-v14.md` (vertical-blank step 5, §Interrupts, ruling R11, the text of the design's device section), `spec/snapshots/format-v19.md` (11 sources, bit 10), `spec/abi/c-odin-v22.md` (the mask `7FF`), `hardware/devices/internal.h` (`IRQ_V2_MASK` `0x7ff`, `IRQ_FRAME_PUBLISHED` after `IRQ_FRAME_START`), `hardware/devices/gfx2_frame.c` (`frame_publication` raises it after the counter), `hardware/devices/gfx2_valid.c` (the wider mask), `hardware/devices/gfx2_quiet.c` if its predicate names the start interrupt, `compiler/runtime/include/cons32.h` (`CONS32_IRQ_FRAME_PUBLISHED` `(1u << 10)`)
- Test: `tests/components/gfx2_frame_test.c`, `gfx2_bus_test.c`, `gfx2_valid_test.c`, `cpu_gfx2_replay_test.c`, `cpu_gfx2_quiet_test.c` (extend each)

**Interfaces:**
- Produces (model): `IRQ_FRAME_PUBLISHED` = 10; `IRQ_V2_MASK` = `0x7ff`. `irq_raise(state, IRQ_FRAME_PUBLISHED)` is called once, in `frame_publication`, after FRAME_PUBLISHED is incremented and the frame state is set to IDLE.
- Produces (guest): `CONS32_IRQ_FRAME_PUBLISHED`.
- No snapshot word is added and no offset moves (design ruling V5). `CONS32_ABI_VERSION` stays 22.

- [ ] Test `publish_raises`: a one-`FILL` list committed with ONCE; on the tick of the publishing vertical-blank edge PENDING gains bit 10 and FRAME_PUBLISHED becomes 1; one edge earlier bit 10 is clear. Bit 10 latches with ENABLE 0.
- [ ] Test `publish_and_start_same_tick`: with a second commit PENDING when the first frame completes, the publishing tick sets bits 10, 9 and 6 together, and FRAME_STARTED is 2.
- [ ] Test `publish_without_flip` and `publish_after_stop`: a frame with no flip bit raises bit 10; a frame in flight when GRAPHICS_RELEASE is written still raises it at its publication; a vertical blank with the frame RUNNING or IDLE does not.
- [ ] Test `ack_same_edge`: bit 10 set from an earlier frame, ACK `0x400` written in the bus transaction of the next publishing edge: PENDING bit 10 reads 1 after that tick. ACK on a non-publishing edge leaves it 0.
- [ ] Test `counts_agree`: over 20 frames of costs from 4,161 to 900,000 edges, acknowledging after each rise, the number of rises equals FRAME_PUBLISHED.
- [ ] Test `mask_11_bits`: on a V2 machine ENABLE accepts `7FF` and reads it back, and bit 11 is not kept; on a V1 machine bits 9 and 10 behave as bit 9 does today. `cons32_devices_irq` is 1 with only bit 10 pending and enabled. The sequencer's interrupt endpoint reads and acknowledges bit 10.
- [ ] Test `snapshot_bit_10`: a V2 machine saved with PENDING bit 10 set restores with it set and continues identically for 600,000 edges; `gfx2_valid` accepts PENDING `0x400` on V2 and a V1 state with bit 10 set is invalid.
- [ ] Test `replay_and_quiet`: the replay and quiet tests that pin PENDING after a frame expect bit 10, and an idle-skip never skips a publishing edge.
- [ ] Apply the specification text, then implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; `make test-desktop` if a host binding names the mask; commit.

### Task 2: The library skeleton: build, host seam, open, close and caps

**Files:**
- Create: `compiler/runtime/include/cons32_g2.h` (every type, constant and prototype of the design), `system/libg2/internal.h` (`G2State`), `system/libg2/host.c` (design ruling V10: `gfx_state`, `gfx_irq_save`, `gfx_irq_restore`, `gfx_wait`, `gfx_timeout_frames`, `gfx_scene_owned`, `gfx_row_transfers`, `gfx2_route_current`), `system/libg2/guard.c` (design ruling V16: `g2_access`, the guarded span), `system/libg2/session.c` (`g2_open`, `g2_close`), `system/libg2/caps.c`, `spec/abi/libg2-v1.md` (status "Draft"; the design's API sections as the contract), `tests/integration/kernel/libg2/session.c`, `tests/integration/kernel/libg2.sh`
- Modify: `compiler/runtime/include/cons32_device.h` and `spec/abi/guest-device-v1.md` (ruling N3), `Makefile` (`LIBG2_SOURCES`, `LIBG2_SHARED`, `LIBG2_NAMES`, `build/libg2.o`, `libgfx-baseline` and its determinism check, ruling N13, `build/libg2-session`, `test-libg2` joined to `test`, `LIBG2.O` on `build/system-v2.img`, ruling N11)

**Interfaces:**
- Consumes: `build/libgfx-objs/v2_set.o`, `v2_commit.o`, `v2_fence.o`, `v2_upload.o`, `v2_cost.o`, `v2_flight.o`; `GraphicsAcquire`, `WaitFrame`, `TaskYield`, `SceneLessee`, `SymLookup`.
- Produces:
  `Cons32DeviceStatus g2_open(uint32_t mode, uint32_t flags);` `Cons32DeviceStatus g2_close(void);`
  `typedef struct { uint32_t version, tram_input, tram_map, tram_output, vram, asset_free, pass_transfers, epoch; } Cons32G2Caps;`
  `Cons32DeviceStatus g2_caps(Cons32G2Caps *out);`
  `#define CONS32_DEVICE_LOST (-35)`; `CONS32_G2_1024` 0, `CONS32_G2_640` 1.
  Internal: `extern G2State g2_state;` `Cons32DeviceStatus g2_access(void);` (OK, INVALID with no session, CONFLICT, LOST; ruling N6 for the interim; callable with interrupts off), `uint32_t g2_guard_begin(Cons32DeviceStatus *status);` and `void g2_guard_end(uint32_t enabled);` (interrupts off, then `g2_access`: the caller writes only when the status is OK), `Cons32DeviceStatus g2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);` (`gfx2_commit_start` in a guarded span, `TaskYield` or a poll through the copy window, `gfx2_commit_settle` in a guarded span, `gfx2_state.settling` cleared when the guard fails: it never returns with the PENDING span open), `void g2_bind_frame(void);` (the empty frame that names the mode's raster pair and the scene pair).
- Open order: SYSTEM_FEATURES, then the claim, GRAPHICS_RELEASE, `gfx2_idle`, RASTER, `gfx2_set_init`, the bind frame with flags 3 and its publication.
- The first step of the task lists the undefined names of the six shared objects with `cons32-ld` and checks that `host.c` closes them with the seven names of design ruling V10. A name that needs another LIBGFX object is reported before any code is written.
- `g2_open` returns BUSY when `GraphicsOwned()` is already 1, before `GraphicsAcquire` (the interim of ruling N6 skips the test while the export is missing).
- `gfx_wait` in `host.c`: `CONS32_GFX_WAIT_NONE` is `TaskYield`; `CONS32_GFX_WAIT_FRAME` is `WaitFrame` until Task 14 (ruling N5).
- `gfx2_route_current` in `host.c` is `GraphicsOwned() && GraphicsEpoch() == g2_state.epoch` (the interim of ruling N6 until Task 12). The library never reaches its one caller, `lock_wait`, because it sends chunks with `sleeps` false; the definition closes the link and fails safe.
- Every device write of `g2_open` and `g2_close` is in a guarded span (design, Guarded spans): `g2_open` tests against the epoch it read right after `GraphicsAcquire`; `g2_close` tests ownership alone and, when the session is lent away, writes nothing and ends the session's state.

- [ ] Test `v2_library_on_v1` (V1 machine): `g2_open(CONS32_G2_1024, 0)` returns `CONS32_DEVICE_FAULT_UNAVAILABLE`; the task holds no graphics claim (another task's `GraphicsAcquire` returns 0), MODE, RASTER and the seven display registers are unchanged, and every other `g2_` call returns `CONS32_DEVICE_INVALID`.
- [ ] Test `open_close` (V2, oracle sizes): `g2_open` returns OK, FRAME_PUBLISHED is 1, `g2_caps` gives `{1, 524288, 65536, 32768, 16777216, 8388608, 223, e}`; `g2_close` leaves GFX_CONTROL bit 0 set, the frame state IDLE and the display registers restored. A second `g2_open` in one program returns `CONS32_DEVICE_BUSY`.
- [ ] Test `open_640`: `g2_open(CONS32_G2_640, 0)` binds the pages `220000` and `2E0000` (`video_inspect` `.v2.raster_page`).
- [ ] Test `exports_only_g2`: `build/libg2.o` exports no name that does not begin `g2_`.
- [ ] Test `both_libraries`: a program linked with `libgfx.o` and `libg2.o` links, since each hides its internals. After its `gfx_open` succeeds, `g2_open` returns BUSY and writes no register (added to this task's probe when Task 12's `GraphicsOwned` exists; until then the test is listed as pending in the script).
- [ ] Test `close_irq_off`: `g2_close` with interrupts off and a frame unpublished returns BUSY and the session stays open.
- [ ] Test `baseline_is_deterministic`: two clean builds of `build/libgfx.o` compare equal, or the task records the weaker comparison of ruling N13.
- [ ] Test `libgfx_unchanged`: `build/libgfx.o` equals the baseline, `make test-libgfx test-libgfx-v2 test-libgfx-identity` pass and the stepped edges are the ten numbers above.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: Frames, fences and waits

**Files:**
- Create: `system/libg2/frame.c` (`g2_frame_wait`, `g2_frame_status`, the wait for the pending slot), `system/libg2/part.c` (opening the owner part, appending a transfer and its descriptor, closing with `JUMP 512`, committing through `g2_commit`; every slot and every run of at most 16 list words written in a guarded span), `tests/integration/kernel/libg2/frames.c`
- Modify: `system/libg2/internal.h`, `spec/abi/libg2-v1.md`, `Makefile`

**Interfaces:**
- Consumes: Task 2's `g2_commit` and guard, `gfx2_commit_start`, `gfx2_commit_settle`, `gfx2_started`, `gfx2_published`, `gfx2_wait`, `gfx2_slot_write`, `gfx2_cost`, `gfx2_charge`, `Gfx2Transfer`.
- Produces:
  `Cons32DeviceStatus g2_frame_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms);`
  `typedef struct { uint32_t state, issued, started, published, cost, remaining, deferred, passes, commands, transfers, submit_cost, text_bytes, bank_words, reserved; } Cons32G2Frame;` (`bank_words` counts the words the last submit wrote to the working banks)
  `Cons32DeviceStatus g2_frame_status(Cons32G2Frame *out);`
  Internal: `Cons32DeviceStatus g2_slot_wait(bool sleeps);` (until the session's last commit has started; BUSY where it cannot sleep), `void g2_part_open(void);` `bool g2_part_fits(uint32_t transfers, uint32_t surfaces, uint32_t cost);` `void g2_part_add(const Gfx2Transfer *t);` `uint32_t g2_part_surface(uint32_t base, uint32_t width, uint32_t height, uint32_t stride, uint32_t word3);` (a slot from 3 to 15, or 0) `Cons32DeviceStatus g2_part_commit(uint32_t flip, uint32_t *fence);`
- The probe drives the internal part calls through a test build of the library that exports them, as `build/libgfx-core.o` does for LIBGFX.

- [ ] Test `one_frame`: a part with one `FILL` commits; GFX_CONTROL reads 2 after the PENDING span and 3 after the start; the fence is COMMIT_SEQ; `g2_frame_wait(f, CONS32_G2_STARTED, 0)` is PENDING before the blank and OK after; PUBLISHED with `0xffffffff` returns OK with FRAME_PUBLISHED advanced by 1; sixty blanks later FRAME_STARTED has not moved.
- [ ] Test `pipeline_60hz`: 30 parts committed back to back, each waiting only in `g2_slot_wait`, each costing under 100,000 edges: FRAME_STARTED advances by 30 in 31 vertical blanks, and no commit discarded an earlier one (FRAME_COMMIT took all 30 stamps). The test fails if a copy window is waited with a vertical blank.
- [ ] Test `pending_span_closed`: after every `g2_part_commit` returns, `gfx2_state.settling` is false and GFX_CONTROL reads 2 or 3, never 3 with the commit state PENDING.
- [ ] Test `guard_refuses`: with the probe's hook making `g2_access` fail from a chosen span on (the test build's switch), a part commit writes no bank word, no COMMIT and no GFX_CONTROL after that span, and returns CONFLICT; failing at the settle leaves `settling` false.
- [ ] Test `slot_wait_busy`: with interrupts off and the previous commit not started, `g2_slot_wait(false)` returns BUSY and COMMIT_SEQ does not change.
- [ ] Test `lease_refused`: with a scene lease held, a part commit returns BUSY and writes nothing; with none the part holds 223 transfers.
- [ ] Test `wait_results`: a fence of `issued + 1` is INVALID; after a GRAPHICS_RELEASE written before the start the wait returns CONFLICT; a 1 ms timeout on a 900,000-edge frame returns PENDING.
- [ ] Test `status_words`: `g2_frame_status` reports state 1 and a falling `remaining` while a frame runs, and the cost the device reports in FRAME_COST.
- [ ] Test `libgfx_unchanged`: `cmp` of `build/libgfx.o`; `make test-libgfx-identity`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: Palette and display calls

**Files:**
- Create: `compiler/runtime/include/cons32_gfx_values.h` (Stage 8 ruling K19), `system/libg2/palette.c`, `system/libg2/display.c` (`g2_present`, `g2_region_set`), `system/libg2/glyphs.c` (the glyph plane and the two read calls), `system/libg2/copper.c` (the Display Copper), `tests/integration/kernel/libg2/display.c`, `tests/integration/kernel/libg2-identity/display_g1.c` and `display_g2.c` with `launch.c` (ruling N4)
- Modify: `compiler/runtime/include/cons32.h`, `cons32_copper_blitter.h`, `cons32_gfx.h` (include the values header; no value changes), `cons32_g2.h`, `tests/integration/kernel/libgfx_identity.sh` (the twin disks), `Makefile`

**Interfaces:**
- Produces: `g2_palette_set`, `g2_palette_get`, `g2_present`, `g2_region_set`, `g2_glyphs`, `g2_glyph_cells`, `g2_glyph_rows`, `g2_glyph_move`, `g2_glyph_load`, `g2_glyph_read`, `g2_font_read`, `g2_copper_commit`, `g2_copper_disable`, with the signatures of the design and LIBGFX v1's argument records under `Cons32G2` names.
- The library keeps the presentation and glyph control words it last wrote in `G2State`, for `g2_restore` (design ruling V11).
- `launch.c` is the identity disk's session program: it reads SYSTEM_FEATURES and runs `/BIN/TST/GFXID1` or `/BIN/TST/GFXID2`.

- [ ] Test `values_header`: `cons32_gfx.h` and `cons32_g2.h` give `CONS32_COPPER_MOVE`, `CONS32_PACK_XY` and the target codes the same values, and every program in the tree still compiles (`make test` builds them).
- [ ] Test `identity_display` (three checkpoints, twins): a palette of 256 entries and a glyph row; a region and a presentation window with a key; a Display Copper list of 48 moves. `cons32-gfxdiff` exits 0.
- [ ] Test `copper_latch`: `g2_copper_commit` returns OK within 3 vertical blanks with no frame running; committed while a 2-interval frame runs it returns after that frame's publication; with interrupts off it returns BUSY and DISPLAY_COPPER is unchanged.
- [ ] Test `reads`: `g2_font_read(65, rows, 1)` equals `build/font8x16.bin` at offset 1,040; `g2_font_read(255, rows, 2)` is INVALID; after `g2_glyph_load` of 32 bytes at glyph 4, `g2_glyph_read(64, bytes, 32)` returns them; offset 32,767 with length 2 is INVALID.
- [ ] Test `libgfx_unchanged`: `cmp` of `build/libgfx.o` (the header change must not move its bytes); `make test-libgfx-identity`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: Assets

**Files:**
- Create: `system/libg2/asset.c` (the heap: first fit, 32 handles, generations, page alignment), `system/libg2/asset_upload.c` (`g2_asset_upload`, `g2_asset_surface`, `g2_asset_info`, the lost mark), `tests/integration/kernel/libg2/assets.c`
- Modify: `system/libg2/caps.c`, `spec/abi/libg2-v1.md`, `Makefile`

**Interfaces:**
- Consumes: `gfx2_upload_step` (one chunk, no sleep) for word-aligned bytes outside the data-stack homes (`gfx2_upload_direct`), and `gfx2_pack_begin` and `gfx2_pack_add` before the span with `gfx2_pack_send(false)` inside it for other bytes, in the library's own loop with a guarded span for each chunk and the waits of `host.c` between chunks (the FRAME hint for a lock, NONE for a busy window); `gfx2_uploads_drained`, `gfx2_flight_names`, `gfx2_flight_note`. `gfx2_upload` and `gfx2_upload_rows` are not called (ruling N2).
- Produces:
  `Cons32DeviceStatus g2_asset_alloc(uint32_t bytes, uint32_t flags, uint32_t *asset);`
  `Cons32DeviceStatus g2_asset_free(uint32_t asset);`
  `typedef struct { uint32_t vram, bytes, width, height, stride, format, lost, reserved; } Cons32G2Asset;`
  `Cons32DeviceStatus g2_asset_info(uint32_t asset, Cons32G2Asset *out);`
  `Cons32DeviceStatus g2_asset_upload(uint32_t asset, uint32_t offset, const uint8_t *bytes, uint32_t length, uint32_t *done);`
  `Cons32DeviceStatus g2_asset_surface(uint32_t asset, uint32_t width, uint32_t height, uint32_t stride, uint32_t format);`
  Internal: `bool g2_asset_resolve(uint32_t asset, Cons32G2Asset *out);` `void g2_assets_lose(void);` `uint32_t g2_asset_take(uint32_t bytes, uint32_t flags);` (for the atlas).
- This is the asset half of Stage 7 Task 12, with ruling L17.

- [ ] Test `asset_heap` (oracle sizes): `g2_caps` reports 8,388,608 free; 0 bytes is INVALID and 6 bytes takes 8; 8,388,612 bytes is NO_SPACE; on a fresh heap two allocations of 65,536 give `800000` and `810000`; freeing everything restores 8,388,608; the 33rd live allocation is NO_SPACE; a freed handle used again is INVALID.
- [ ] Test `asset_page`: after an allocation of 100 bytes, `CONS32_G2_ASSET_PAGE` with 100 bytes gives `810000` and takes 65,536.
- [ ] Test `upload_and_read`: 4,100 bytes arrive in 5 chunks and the host reads them from VRAM in a saved snapshot; an odd `offset` or `length` is INVALID; a range past the asset's end is INVALID and writes nothing.
- [ ] Test `upload_lock`: an upload to an asset that the frame in flight names returns OK after that frame's publication, with UPLOAD_REFUSALS above 0; with interrupts off it returns BUSY and `*done` is 0; an upload to an asset on another page meanwhile returns OK at once.
- [ ] Test `upload_guard`: with `g2_access` made to fail after the second of five chunks, `g2_asset_upload` returns CONFLICT with `*done` 2,048 and UPLOAD counters show no third OPEN. The same with an unaligned source, which goes through the packer.
- [ ] Test `free_busy`: `g2_asset_free` of an asset named by a committed, unpublished frame returns BUSY, and OK after the publication.
- [ ] Test `surface_rules`: a surface whose extent passes the asset is INVALID; format 1 (4 bpp) is INVALID; `g2_asset_info` returns what was set.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 6: Raw list mode

**Files:**
- Create: `system/libg2/raw.c`, `tests/integration/kernel/libg2/raw.c`
- Modify: `system/libg2/frame.c` and `part.c` (BUSY in raw mode), `spec/abi/libg2-v1.md`, `spec/abi/libgfx-v3.md` (§Advanced access and ruling G9 withdrawn, pointing at `libg2-v1.md`; this is the design's conflict 1 and needs the controller's word before the edit), `Makefile`

**Interfaces:**
- Produces: `g2_raw_begin`, `g2_raw_words`, `g2_raw_slot`, `g2_raw_commit`, `g2_raw_result`, `g2_raw_stop`, `g2_raw_end`, with the signatures of the design. `CONS32_G2_RAW_REPEAT` 1, `CONS32_G2_RAW_FLIP_RASTER` 2, `CONS32_G2_RAW_FLIP_SCENE` 4.
- `g2_raw_begin` zeroes the list bank, so an unwritten list is `END`. `g2_raw_words` refuses a range past word 1,023 and `g2_raw_slot` slots 0 and 255, with INVALID. `g2_raw_commit` writes GFX_CONTROL 0 for REPEAT after the observed PENDING, and 2 otherwise, in a guarded span, and does not return with the PENDING span open. `g2_raw_end` runs `gfx2_set_init` and the bind frame again.
- This is the list half of Stage 7 Task 12. Its `advanced_v1` test is Task 2's `v2_library_on_v1`.

- [ ] Test `raw_once`: a raw list of one `FILL` to a role-1 surface with FLIP_RASTER shows the fill at a checkpoint and runs once (FRAME_STARTED advances by 1 over 60 vertical blanks).
- [ ] Test `raw_repeat`: with REPEAT FRAME_STARTED advances every blank and source 10 rises every blank; an upload to an asset the list's surface names returns `CONS32_DEVICE_REFUSED` at once; an upload to a spare asset succeeds; `g2_asset_free` of the named asset returns BUSY; `g2_raw_stop` returns with the frame state IDLE and GFX_CONTROL bit 0 set.
- [ ] Test `raw_refused`: a list whose first word is `41000000` makes `g2_raw_commit` return INVALID; `g2_raw_result` gives code 1 and index 0; the previous list stays in force.
- [ ] Test `raw_gates`: in raw mode a frame-part commit returns BUSY while `g2_palette_set`, `g2_caps` and `g2_asset_upload` work; `g2_raw_begin` under a scene lease returns BUSY; after `g2_raw_end` a part commits and publishes.
- [ ] Test `raw_irq_off`: `g2_raw_commit` with interrupts off and no copy window open returns OK after polling its own window; with a window open it returns BUSY and COMMIT_SEQ does not change; `g2_raw_stop` with a frame running returns BUSY.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 7A: The draw list: commands, clipping and a single-pass submit

**Files:**
- Create: `system/libg2/list.c` (`g2_list_init`, the walk with its 16,384-node bound, hidden commands), `system/libg2/list_emit.c` (a command to its transfers: clipping by frame builder ruling F10, window surfaces, asset surfaces), `system/libg2/submit.c` (`g2_submit`: the steps of the design, a single pass, every bank word written), `tests/integration/kernel/libg2/list.c`, `tests/integration/kernel/libg2-identity/drawing_g1.c` and `drawing_g2.c`
- Modify: `cons32_g2.h`, `spec/abi/libg2-v1.md`, `Makefile`

**Interfaces:**
- Consumes: Task 3's part calls, Task 5's `g2_asset_resolve`.
- Produces:
  `typedef struct Cons32G2Cmd { ... } Cons32G2Cmd;` and `Cons32G2List`, as the design lays them out (40 and 20 bytes);
  `CONS32_G2_OP_CLIP` 1, `_FILL` 2, `_COPY` 3, `_KEY` 4, `_EXPAND` 5, `_LINE` 6, `_TEXT` 7; `CONS32_G2_HIDDEN` `0x80`; `CONS32_G2_FRONT` `0xFFFFFFFF`;
  `CONS32_G2_FLIP` 1, `CONS32_G2_WAIT` 2, `CONS32_G2_NOWAIT` 4, `CONS32_G2_REBUILD` 8;
  `Cons32DeviceStatus g2_list_init(Cons32G2List *list);`
  `Cons32DeviceStatus g2_submit(Cons32G2List *list, uint32_t flags, uint32_t *fence);`
- A list that needs more than one pass returns `CONS32_DEVICE_NO_SPACE` until Task 7B. A `TEXT` command returns NO_SPACE until Task 8.

- [ ] Test `identity_drawing` (eight checkpoints, twins, in each mode): a full-page fill; a fill the clip cuts on all four sides; a 300 × 200 outline of four fills in XOR; `COPY` from an asset with a source clipped by its edge; `KEY`; `EXPAND` clipped on the left by 3 pixels, opaque and transparent; the eight octants of `LINE` and one clipped line; each of the four logic modes for a fill and a copy. The LIBGFX twin draws the same with `gfx_fill`, `gfx_blit`, `gfx_blit_key`, `gfx_expand` and `gfx_line`.
- [ ] Test `walk_bound`: a list of 16,385 hidden commands and a cyclic list of three commands each return INVALID, commit nothing (COMMIT_SEQ unchanged) and return in bounded time.
- [ ] Test `front_source`: a `COPY` from `CONS32_G2_FRONT` shows the previous picture shifted, and one that names it as a destination cannot be expressed.
- [ ] Test `sixty_hertz`: 60 submits of a 20-command list whose frame costs under 200,000 edges take 61 vertical blanks.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 7B: The draw list: passes, incremental writes and the submit flags

**Files:**
- Create: `system/libg2/list_pass.c` (pass boundaries, `g2_list_measure`), `system/libg2/shadow.c` (the RAM shadow of the owner part, its generation, the word compare), `tests/integration/kernel/libg2/passes.c`
- Modify: `system/libg2/list.c`, `submit.c` (passes, the shadow, `CONS32_G2_WAIT`, `NOWAIT`, `REBUILD`), `cons32_g2.h`, `spec/abi/libg2-v1.md`, `Makefile`

**Interfaces:**
- Consumes: Task 7A.
- Produces:
  `typedef struct { uint32_t passes, commands, transfers, cost; } Cons32G2Measure;`
  `Cons32DeviceStatus g2_list_measure(const Cons32G2List *list, Cons32G2Measure *out);`
  Internal: `void g2_shadow_invalidate(void);` (raises the generation; called by every `gfx2_set_init` path, a failed guarded span, a multi-pass submit and a submit that fails after its first bank write).
- Incremental writes are design ruling V13: every submit emits every command, and only bank words that differ from the shadow are written. There is no per-command revision and no touch macro.
- Bank writes are counted by `bank_words` in `g2_frame_status` and checked against the working set as MCP `gfx_timeline` (`"set": "working"`) or a saved snapshot shows it. No bus-write counter is added to the simulator.

- [ ] Test `whole_or_nothing`: a list of 300 fills takes 2 passes (`g2_list_measure` gives 2, 300, 300); COMMIT_SEQ advances by 2; the raster front index changes once, at the second publication; a host sample between the two publications shows the old picture.
- [ ] Test `pass_limits`: 224 fills take 2 passes and 223 take 1; 14 distinct asset sources take 2 passes; a command whose cost passes 8,000,000 edges with what is before it starts a new pass; a list of 1,785 fills returns NO_SPACE and commits nothing.
- [ ] Test `incremental`: the second submit of an unchanged 100-command list reports `bank_words` 0 and the working set is unchanged; moving one `FILL` writes only the words of its descriptor that changed; a `FILL` moved outside the clip and a `COPY` switched to a fourteenth asset each write the shifted words after it and no others; after a `CONS32_G2_REBUILD` submit every word is written.
- [ ] Test `history_free`: for 200 random edits (moves, relinks, removals, colour and mode changes, hidden bits) applied between submits, the working set after each incremental submit equals the working set after a `CONS32_G2_REBUILD` submit of the same list.
- [ ] Test `shadow_invalidated`: after `g2_raw_end`, after a 2-pass submit and after a guard failure in the middle of step 4, the next submit writes every word.
- [ ] Test `submit_irq_off`: with interrupts off a single-pass submit whose predecessor has started returns OK; with the predecessor pending it returns BUSY with COMMIT_SEQ unchanged; a 2-pass list returns BUSY. `CONS32_G2_NOWAIT` gives the same three results with interrupts on.
- [ ] Test `submit_wait`: with `CONS32_G2_WAIT` a loop of submits runs at 30 Hz, and the call returns after the frame's publication.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 8: The draw list: text and the atlas

**Files:**
- Create: `system/libg2/font.c` (the 4,096-byte glyph cache, `g2_font_reload`), `system/libg2/atlas.c` (`g2_text_atlas`, the two copies, places by capacity, which copy a frame names), `system/libg2/list_text.c` (packing a command's glyphs, uploading to the copy in turn, the `EXPAND` and the opaque `FILL`), `tests/integration/kernel/libg2/text.c`, `tests/integration/kernel/libg2-identity/text_g1.c` and `text_g2.c`
- Modify: `system/libg2/list_emit.c`, `submit.c`, `spec/abi/libg2-v1.md`, `Makefile`

**Interfaces:**
- Consumes: `g2_asset_take`, Task 5's guarded chunk loop with `gfx2_pack_begin`, `gfx2_pack_add` and `gfx2_pack_send(false)`. `gfx2_upload` and `gfx2_upload_rows` are not called (ruling N2).
- Produces: `Cons32DeviceStatus g2_text_atlas(uint32_t lines);` `Cons32DeviceStatus g2_font_reload(void);`
- A text command takes `4 × ceil(capacity / 4)` bytes by 16 rows of each copy. A submit names one copy in every pass, the copy the submit before it did not, and uploads to it before its first pass. A submit compares each text command's count and glyph bytes with the atlas's RAM copy of what its place last held; where they differ it updates that copy and marks the place stale in both atlas copies (two marks in the command's library words). A place is uploaded to an atlas copy when that copy comes up and the place is stale in it.

- [ ] Test `identity_text` (six checkpoints, twins): a 1-glyph, a 5-glyph and a 128-glyph string; opaque and transparent; clipped on the left inside a glyph; XOR opaque text drawn in two consecutive frames; text after `g2_font_reload` with a changed Font RAM glyph. The LIBGFX twin uses `gfx_text`.
- [ ] Test `text_grows`: one command of capacity 64 whose count goes 0, 1, 2, … 64 over 65 submits shows each string whole at its checkpoint; the 65 submits take 66 vertical blanks; `text_bytes` in `g2_frame_status` is the bytes of one place for each submit after the first two.
- [ ] Test `two_copies`: after a change, exactly two consecutive submits upload the command (UPLOAD counters through `video_inspect`), the third uploads nothing, and UPLOAD_REFUSALS stays 0 through 120 submits of changing text.
- [ ] Test `whole_string`: a host sample taken at every publication during `text_grows` never shows a string with a missing or half-drawn last glyph.
- [ ] Test `atlas_limits`: with `g2_text_atlas(32)`, 32 commands of capacity 128 fit and the 33rd makes the submit return NO_SPACE with nothing committed; capacity 0 or 129 is INVALID; a count above the capacity is INVALID; a submit with a text command and no atlas is NO_SPACE.
- [ ] Test `many_texts_one_surface`: 100 text commands of capacity 8 draw in one pass.
- [ ] Test `untouched_glyphs_seen`: a glyph byte changed in the program's buffer with no other edit is drawn by the next submit, and opaque text switched from replace to XOR goes from one transfer to two with the working set equal to a `CONS32_G2_REBUILD` submit's.
- [ ] Test `text_irq_off`: with interrupts off and the upload window free the submit returns OK; with another upload open it returns BUSY and commits nothing.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 9: Kernel ABI v9 (no code)

**Files:**
- Create: `spec/abi/kernel-v9.md`
- Modify: `spec/abi/kernel-v8.md` (the interim section points at v9), `spec/abi/kernel-v6.md` (one line under §The save list and one under §BlitWait pointing at v9 for V2 machines), `spec/abi/libgfx-v3.md` (item 20 and §The queue "Waiting": `BlitWait` on V2 is v9's), `spec/abi/libgfx-v3-frames.md` (§VRAM map: the kernel reserve row reads "unused"; the design's conflicts 5 and 8), `docs/adr/0028-gui-session-support.md` (an amendment: no save list on a V2 machine, pointing at kernel v9), `docs/superpowers/plans/2026-12-10-graphics-v2-stage8-kernel.md` (a note at the top: replaced for V2 machines by this plan; Tasks 3 to 5 not built)

**Interfaces:**
- Produces, as specified text that Tasks 10 to 13 implement, the exports `GraphicsEpoch`, `GraphicsOwned`, `GraphicsWait` and `GraphicsRestores`, appended after `PipeOutputAttached` so no earlier shim moves, with the contracts of the design's kernel section.
- Kernel v9 has these sections, each stating the V1 rule it replaces: **Detection** (K1); **Interrupts** (ENABLE `4E7` on V2 and `E7` on V1; source 10's handler and its place in the order; source 9 not enabled); **BlitWait** (quiet, the 64-blank bound, -6 where it cannot wait, and that a non-owner calling it while another program submits every blank gets -6 after about a second); **GraphicsWait** (the caller reads FRAME_PUBLISHED before it tests whether a frame is in flight); **The epoch** (the six events, the wake, `GraphicsOwned`); **Graphics task end** (K4); **Borrowing** (kernel v6's six steps with the V2 steps 3 to 5: the release, the settle, the zero working set, the reset regions and the glyph plane off); **The hold** (no save; the seven registers kept; the region reset, the glyph plane off and the lender's bind frame; `GraphicsRestores`, which on a V1 machine is kept and has no effect; four holds); **A borrower's return** (the same steps from the release on, in the HOLD task, the lender's bind frame before `0900xx03`); **GraphicsResume** (the region reset, the glyph plane off, black in entry 0 of both palettes and the borrower's bind frame, ruling V9; -5 only for a refused bind frame); **Work in flight** (K15); **Arbitration of the working set** (K13); **The scene lease** (K16); **The sequencer** (K17); **Console switching**; **What is not saved** (everything: K9 extended); **Exports**; **Rulings**, with K1, K4, K5, K9, K11 to K13 and K15 to K21 as accepted and K2, K3, K6 to K8, K10 and K14 as replaced, each with the owner's date.

- [ ] Write `spec/abi/kernel-v9.md` with status "Draft".
- [ ] Check the numbers against their sources: the bind frame's cost against the command-list ISA (two `FILL`s: the raster back page of the mode, `1 + 32 + 8 × H + 2 × T` with H 768 or 480, and the 640 × 480 scene back page, plus the frame base and the memory term, with T and bytes from the transfer rules), for both raster modes, and the 64-blank bound against `FRAME_COST_MAX`.
- [ ] Write the deltas. Each replaced ruling keeps its letter and gains "replaced by kernel v9".
- [ ] `make check` passes; commit. Offer the draft to the owner with decisions D2 to D4 before Task 10.

### Task 10: The kernel's device layer

**Files:**
- Create: `kernel/gfx_device.h`, `kernel/gfx_device.c` (detection and dispatch), `kernel/gfx_device_v1.c` (today's register writes, moved), `kernel/gfx_device_v2.c`, `kernel/test/gfx_device_test.c`
- Modify: `kernel/main.c` (`gfx_device_init` before the scheduler starts), `kernel/graphics.c`, `graphics_hold.c`, `graphics_lend.c`, `graphics_resume.c` (every `CONS32_BLIT_*`, `CONS32_GRAPHICS_RELEASE` and `graphics_v2()` test becomes a layer call), `kernel/graphics_save.c` (`save_settle` calls `gfx_device_settle`), `kernel/seq_jobs.c` (`graphics_v2` reads the layer's flag), `kernel/seq_open.c` (K17), `kernel/test/main_test.c`, `Makefile` (kernel sources; `test-kernel-v2`)

**Interfaces:**
- Consumes: `cons32_gfx2.h`.
- Produces:
  `extern bool gfx_device_v2;` `void gfx_device_init(void);`
  `void gfx_device_release(void);` (V1: GRAPHICS_RELEASE and BLIT_QUEUE_CONTROL 0. V2: GRAPHICS_RELEASE)
  `void gfx_device_start(void);` (a borrower's start. V1: BLIT_MODE 0 and BLIT_QUEUE_CONTROL 0. V2: nothing)
  `bool gfx_device_quiet(void);` (V1: BLIT_STATUS BUSY clear. V2: the three states of Global Constraints)
  `bool gfx_device_settle(void);` (V1: today's `save_settle` body. V2: K5, a vertical blank at a time, false after 64, logged once; called without the lock)
  `void gfx_device_zero_set(void);` (V2: zeroes both working banks in steps under the lock; V1: nothing)
  `#define GFX_SETTLE_FRAMES 64u`.
- This is Stage 8 Task 2 without its `BlitWait` rule, which Task 11 replaces.

- [ ] Test `detect` (in-kernel): `gfx_device_v2` is false on a V1 machine and true on a V2 machine.
- [ ] Test `boot_v2` (`test-kernel-v2`): `build/kernel-test.c32n` runs its suite on `cons32-monitor --graphics v2` with no kernel trap; the tests that drive V1 registers report `skipped on V2` and the count is printed.
- [ ] Test `release_v2`: after a graphics owner ends on a V2 machine, GFX_CONTROL bit 0 is set, GLYPH_CONTROL is 0, region 0 is the 1024 × 768 identity, the seven display registers are the console's and the next `GraphicsAcquire` returns 0.
- [ ] Test `settle_v2`: with a frame of 600,000 edges running, `gfx_device_settle` returns true after its publication and not before; with a free-running list it returns false after 64 vertical blanks and logs one line.
- [ ] Test `zero_set`: after `gfx_device_zero_set` both working banks read zero through the bus and no span with interrupts off passed the kernel's interrupt-mask limit (`make bench-console`'s probe).
- [ ] Test `seq_scratch_v2`: `SeqOpen` with `scratch_bytes` 4,096 and graphics authority returns -4 on V2 and what it returns today on V1.
- [ ] Test `v1_unchanged`: `make test-kernel test-lend test-console-switch test-scene-lease test-graphics-claim-v2` pass unedited.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 11: Source 10 in the kernel: `GraphicsWait` and `BlitWait`

**Files:**
- Create: `kernel/timing/graphics_wait.c` (the wait list, `GraphicsWait`, `publish_interrupt`, `graphics_waiters_wake`), `kernel/test/graphics_wait_test.c`
- Modify: `kernel/sched.c` (ENABLE gains `CONS32_IRQ_FRAME_PUBLISHED` when `gfx_device_v2`; the handler calls `publish_interrupt` after `frame_interrupt`), `kernel/timing/events.c` (`BlitWait` on V2), `kernel/timing.h`, `kernel/task_end.c` or wherever a `WaitFrame` sleeper is unlinked at task end (the new list too), `kernel/exports.c`, `kernel/include/kernel.h`, `kernel/test/blit_wait_test.c` (its V2 half), `Makefile`

**Interfaces:**
- Produces:
  `uint32_t GraphicsWait(uint32_t published);` (design ruling V7)
  `void publish_interrupt(void);` (acknowledges source 10 and readies every sleeper, in the order they slept)
  `void graphics_waiters_wake(void);` (for the epoch, Task 12)
  `int32_t BlitWait(void);` on V2: 0 when quiet; else a vertical blank at a time for at most `GFX_SETTLE_FRAMES`, then -6; with interrupts off or from the idle task, 0 or -6 at once.
- A held task that is woken is only made ready to resume, as for every other wake (kernel v6 §The held state).

- [ ] Test `enable_mask`: ENABLE reads `4E7` after boot on a V2 machine and `E7` on a V1 machine. PENDING bit 10 is clear after a publication with a sleeper and after one with none.
- [ ] Test `wait_wakes_on_publication`: a task that commits a 600,000-edge frame and calls `GraphicsWait(p)` returns in the interrupt that follows the publishing blank, with `p + 1`, and did not run at the two blanks in between (a counter the task would bump).
- [ ] Test `wait_no_lost_wake`: `GraphicsWait(p)` called after the publication already happened returns at once with `p + 1`; called from the idle task it returns at once.
- [ ] Test `wait_v1`: on a V1 machine `GraphicsWait(0)` returns 0 at the next vertical blank.
- [ ] Test `wait_killed`: a task killed while it sleeps in `GraphicsWait` leaves the list, and the next publication readies nobody and traps nothing.
- [ ] Test `blitwait_v2`: with the device quiet `BlitWait` returns 0 without a switch; with a 600,000-edge frame running it returns 0 after the publication; with a commit VALIDATING it returns 0 once the commit has started and its frame is published; with a free-running raw list it returns -6 after 64 vertical blanks; with interrupts off and a frame running it returns -6 at once.
- [ ] Test `v1_unchanged`: `blit_wait_test`'s V1 half and `make test-kernel` pass unedited.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 12: The epoch, borrowing, task end and the scene lease on V2

**Files:**
- Create: `kernel/graphics_epoch.c` (the counter, `GraphicsEpoch`, `GraphicsOwned`, `GraphicsRestores` and its per-task flag), `kernel/test/graphics_epoch_test.c`, `kernel/test/graphics_lend_v2_test.c`
- Modify: `kernel/graphics.c` (`graphics_set_owner` raises the epoch and wakes the waiters; task end, K4; a return to the lender zeroes the working set), `kernel/graphics_lend.c` (the V2 borrow: release, settle, `gfx_device_zero_set`, the borrower's start), `kernel/scene_lease.c` (comments only, unless a test shows a V1 register in its path), `kernel/exports.c`, `kernel/include/kernel.h`, `kernel/graphics_lend.h`, `tests/integration/kernel/console_switch.sh` and `scene_lease.sh` (an optional graphics argument), `Makefile` (`test-console-switch-v2`)

**Interfaces:**
- Produces:
  `uint32_t GraphicsEpoch(void);` `int32_t GraphicsOwned(void);` `int32_t GraphicsRestores(int32_t on);`
  `void graphics_epoch_bump(void);` (raises the count and calls `graphics_waiters_wake`)
- The epoch rises by one at a first claim, a borrow, a hold, a resume, a borrower's end and an owner's end, on both machines. It does not rise at a `SceneLease`, a `SceneReturn` or a console switch. There is no `GraphicsPartition`.
- The borrow on V2 keeps kernel v6's six steps: step 3 is `gfx_device_release`, step 4 `gfx_device_settle` and `gfx_device_zero_set`, step 5 the reset region table and the glyph plane off.

- [ ] Test `epoch_counts` (in-kernel, both machines): the six events each add 1, and a lease, a return of a lease and a console switch add 0.
- [ ] Test `owned`: the owner reads 1, a lender whose screen is borrowed reads 0 and its borrower 1, a held borrower's lender reads 1, and a task with no claim reads 0. The call works with interrupts off.
- [ ] Test `restores_flag`: `GraphicsRestores(1)` from the owner returns 0 and from another task -1; the flag is cleared at the task's end and is per task.
- [ ] Test `epoch_wakes`: a task asleep in `GraphicsWait` when the screen is borrowed is readied by the borrow and finds the epoch changed.
- [ ] Test `borrow_v2`: after a borrow both working banks read zero, GFX_CONTROL is 1, and the borrower's `g2_open` returns OK and publishes.
- [ ] Test `return_v2`: when the borrower exits, the lender gets `0900xx03`, both banks read zero and the epoch has risen by 2 since before the borrow. (The lender's bind frame at the return is Task 13's, which moves the return into the HOLD task.)
- [ ] Test `owner_end_mid_frame`: an owner killed while its 600,000-edge frame runs leaves the device stopped after that frame's publication; the shell's text console is shown at once; the next owner's `g2_open` returns OK.
- [ ] Test `console_switch_v2`: Ctrl+Alt+F2 over a running `LIBG2` program shows the text console, the program keeps committing (FRAME_STARTED rises), the epoch does not change, and Ctrl+Alt+F12 shows its picture again.
- [ ] Test `lease_across_lend`: a lessee holds the scene part; the owner's screen is borrowed; `SceneLessee()` reads 0 and the epoch rose.
- [ ] Test `v1_unchanged`: `make test-kernel test-lend test-console-switch test-scene-lease test-vcon test-pixels` pass unedited.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 13: The hold and the resume with no save

**Files:**
- Create: `kernel/graphics_bind.c` (the kernel's bind frame: the frame descriptor, one surface, one `FILL`, the commit with STOP and ONCE, the wait for its publication, the zero set), `kernel/test/graphics_hold_v2_test.c`
- Modify: `kernel/graphics_hold.c`, `graphics_resume.c`, `graphics_worker.c` (the V2 step order; `save_pages`, `restore_pages` and the pool runs are V1 only), `kernel/graphics.c` and `graphics_lend.c` (a borrower's return on V2 runs in the HOLD task and publishes the lender's bind frame; the borrower's start is shared with the hold and the resume), `kernel/graphics_lend.h` (`GraphicsHold` gains the borrower's seven registers for V2), `tests/integration/kernel/graphics_claim_v2.sh` (the hold key now holds a borrower that restores, and still ends one that does not), `tests/integration/kernel/lend.sh` (an optional graphics argument), `tests/kernel/programs/v2claim.c` (a `GraphicsRestores` variant), `Makefile` (`test-lend-v2`)

**Interfaces:**
- Consumes: Tasks 10 to 12; `group_hold`, `lend_restore_lender` (unchanged).
- Produces: `bool kernel_bind_frame(uint32_t raster_mode);` (design ruling V9: the frame descriptor names the mode's raster pair and the scene pair with SCENE_SIZE 640 × 480 and both flips; two `FILL`s of colour 0 over the raster back page and the scene back page; false when the device refuses the commit).
- The borrower's start (`start_borrower` in `graphics_lend.c`: the reset region table and the glyph plane off) runs before every bind frame.
- The hold on V2, in the save task: (1) hold the tasks and end their jobs and sound, as V1; (2) if the borrower's `GraphicsRestores` flag is clear, end it with `0901xx03` and stop (ruling N8); (3) keep the borrower's seven display registers; (4) release and `gfx_device_settle`; (5) `gfx_device_zero_set`; (6) restore the lender's seven registers and run the borrower's start; (7) `kernel_bind_frame` for the lender's RASTER; (8) `gfx_device_zero_set`; (9) make the lender the owner, raise the epoch and queue `0900xx02`. No pool run is taken and no memory is copied.
- A borrower's return on V2 takes steps (4) to (8) in the HOLD task, then makes the lender the owner, raises the epoch and queues `0900xx03`.
- The resume on V2, in the caller's time: (1) release and settle; (2) keep the caller's seven registers; (3) zero the set, write the borrower's seven registers and run the borrower's start; (4) write black (`000000`) to entry 0 of the raster palette and of the scene palette; (5) `kernel_bind_frame`; (6) zero the set; (7) ownership, the epoch, `0900xx01` and the hold's tasks, as on V1.

- [ ] Test `hold_takes_nothing` (in-kernel, V2): the pool's free page count is the same before and after a hold, and `GraphicsHold` holds seven register words.
- [ ] Test `hold_four`: four borrowers are held at once on a V2 machine with the minimum VRAM and each resumes; a fifth hold does nothing, as on V1.
- [ ] Test `hold_without_restores`: a borrower that never called `GraphicsRestores(1)` is ended by the hold key with `0901xx03`, as `graphics_claim_v2.sh` asserts today.
- [ ] Test `hold_mode_change`: a 1024 lender holds a 640 borrower. After the hold `video_inspect` shows the 1024 raster pair, RASTER and MODE are the lender's, the exported frame is one flat colour (entry 0 of the palette the borrower left), GLYPH_CONTROL is 0 and both working banks read zero. The same with a 640 lender and a 1024 borrower.
- [ ] Test `return_bind_frame`: a 640 borrower of a 1024 lender exits; before `0900xx03` reaches the lender, the 1024 pair is bound and the exported frame is one flat colour.
- [ ] Test `resume_bind_frame`: the lender sets raster palette entry 0 to `FF0000`, scene palette entry 0 to `00FF00`, enables the scene in its presentation control, draws its scene and turns the glyph plane on with text. After `GraphicsResume` of a 640 borrower from that 1024 lender, `video_inspect` shows the raster pages `220000` and `2E0000`, RASTER and MODE are the borrower's, the exported frame is black (`000000`) everywhere, GLYPH_CONTROL is 0, both working banks read zero, GFX_CONTROL bit 0 is set and the epoch rose by 1 at the hold and 1 at the resume. The test also runs with the borrower's kept presentation control enabling the scene.
- [ ] Test `resume_cost`: the bind frame's COMMIT_COST is the figure Task 9 computed for each raster mode, and `GraphicsResume` and the hold each finish within that many edges plus three vertical blanks.
- [ ] Test `discarded_commit`: a borrower held between its COMMIT and its frame's start resumes with the commit state NONE.
- [ ] Test `killed_during_resume`: a borrower killed while the bind frame runs leaves the caller with -4, its display back and the working set zero.
- [ ] Test `v1_lend_unchanged`: `make test-lend` and `make bench-lend` behave as before on V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 14: The library on the kernel's services: waits, CONFLICT, LOST and `g2_restore`

**Files:**
- Create: `system/libg2/epoch.c` (`g2_access` in full, `g2_restore`, what is marked lost), `tests/integration/kernel/libg2/epoch.c`, `tests/kernel/programs/g2lender.c` and `g2borrower.c`, `tests/integration/kernel/libg2_lend.sh`
- Modify: `system/libg2/host.c` (for `CONS32_GFX_WAIT_FRAME`, `gfx_wait` reads `p` = FRAME_PUBLISHED first, then sleeps in `GraphicsWait(p)` if the frame state is RUNNING or COMPLETE, else in `WaitFrame`; `CONS32_GFX_WAIT_NONE` stays `TaskYield`; ruling N5 ends; `gfx2_route_current` uses the exports), `system/libg2/session.c` (`GraphicsRestores(1)` at open; the exports are required, ruling N6 ends), `frame.c`, `submit.c`, `asset_upload.c`, `raw.c`, `atlas.c` (the test at each entry and in each span), `spec/abi/libg2-v1.md` (status "Implemented"), `Makefile` (`test-libg2-lend`)

**Interfaces:**
- Consumes: `GraphicsEpoch`, `GraphicsOwned`, `GraphicsWait`, `GraphicsRestores`.
- Produces: `Cons32DeviceStatus g2_restore(void);`
- `g2_access` returns CONFLICT while `GraphicsOwned()` is 0, LOST while it is 1 and the epoch is not the session's, and is called with interrupts off at the start of every guarded span (design, Guarded spans), before any device write.
- `g2_restore`: reads the epoch once; then, each in guarded spans that test owned and that epoch, GRAPHICS_RELEASE, `gfx2_idle`, RASTER and the kept register words, `gfx2_set_init`, the bind frame; then `g2_assets_lose`, every text command changed (the atlas generation rises), the shadow invalidated, raw mode left, and the epoch it read recorded.
- Which calls test the epoch is the design's list: `g2_caps`, `g2_close`, `g2_restore`, `g2_list_init`, `g2_list_measure`, `g2_asset_alloc`, `g2_asset_info` and `g2_asset_surface` do not.

- [ ] Test `lost_after_hold` (`libg2_lend.sh`): `g2borrower` draws a list with an asset sprite and text; the hold key holds it; `g2lender` fills the asset heap's first megabyte, sets another palette and presents; `GraphicsResume` returns 0. The borrower's next `g2_submit` returns `CONS32_DEVICE_LOST`, every later call that tests the epoch returns LOST and the calls that do not test it succeed, `g2_asset_info` reports `lost` 1 for each asset with its address unchanged; after `g2_restore`, a palette set and the asset uploads, its submit shows the frame a run without a hold shows (the script compares `frame_read` samples at eight fixed rectangles).
- [ ] Test `lender_conflict_then_lost`: while lent away the lender's `g2_submit` and `g2_asset_upload` return CONFLICT and write nothing (COMMIT_SEQ and UPLOAD counters as the borrower left them); after the returned event they return LOST, and `g2_restore` returns OK.
- [ ] Test `sleeper_woken`: a lender asleep in `g2_frame_wait(f, CONS32_G2_PUBLISHED, 0xffffffff)` when the screen is borrowed returns CONFLICT without a timeout; a fence issued before the change returns LOST after the screen is back.
- [ ] Test `restore_while_away`: `g2_restore` while another task has the screen returns CONFLICT.
- [ ] Test `handover_race` (design ruling V16, review C1): `g2lender` runs a loop of 100-command submits with text and a 256 KiB asset upload. `g2borrower` borrows at many instants, chosen by a sweep of the borrow's start edge across one submit and one upload: inside step 4's bank writes, between two upload chunks, between COMMIT and the settle, and inside the copy window. For each instant the host saves the borrower's working banks, its asset heap's first megabyte and GFX_CONTROL after the borrower's `g2_open`, lets the lender run 10 more vertical blanks, and compares: every byte equal, and COMMIT_SEQ and the UPLOAD counters moved only by the borrower's own calls. The lender's calls return CONFLICT.
- [ ] Test `pending_span_at_borrow`: the borrow lands while the lender is between COMMIT and its settle; the borrower then runs a REPEAT raw list with GFX_CONTROL 0 and later `g2_raw_stop`. The borrower's list runs at every vertical blank (FRAME_STARTED advances by one a blank, so no ONCE was written to it) until `g2_raw_stop`, after which FRAME_STARTED stops and GFX_CONTROL bit 0 stays set while the lender keeps running.
- [ ] Test `raw_lost`: a program in raw mode with a free-running list is held and resumed; its `g2_raw_commit` returns LOST; after `g2_restore` and `g2_raw_begin` its list runs again.
- [ ] Test `wait_on_publication`: a 600,000-edge frame followed by `g2_frame_wait` for its publication wakes the task once (`TaskInfo`'s switch count rises by 1, not by 3).
- [ ] Test `no_exports_no_open`: on a kernel image built without the four exports (the test kernel's switch), `g2_open` returns `CONS32_DEVICE_FAULT_UNAVAILABLE`.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 15A: The GUI behind one graphics file, V1 byte-identical

**Files:**
- Create: `system/gui/draw.h` (the GUI's own drawing interface: fills, the pane copy, the queue's entries, the palette, the glyph plane, the Display Copper, present and the frame wait), `system/gui/draw_v1.HC` (those over LIBGFX, holding every `gfx_` call the GUI makes today)
- Modify: every GUI file that calls `gfx_` today: `system/gui/bench.HC`, `chrome.HC`, `cmdline.HC`, `fullscreen.HC`, `gui.HC`, `icons.HC`, `look.HC`, `pane.HC`, `pane_ink.HC`, `pixel_pane.HC`, `scene_pane.HC`, `text_pane.HC`, and `gui.h` (calls go through `draw.h`; `look.HC` reads Font RAM through it); `make/gui.mk` (`build/programs/GUI` links `draw_v1.HC`, and nothing else changes)

**Interfaces:**
- Rules: ruling N9 (the V1 build composes today's frames). No V2 code yet.
- The step before any code lists every `gfx_` call under `system/gui/` with `grep` and maps each to a `draw.h` entry; the file list above is that grep on 2026-12-11 and the task adds any file it finds besides. A call with no V2 counterpart is reported in the task's report for Task 15B, not worked around.

- [ ] Test `gui_v1_unchanged`: `make test-gui` passes with no expectation edited, and three GUI states (the empty desktop, two text panes with the command line, a pixel pane) give `frame_read` samples equal to those recorded before the change.
- [ ] Test `gui_bench_gate` (owner decision D2): `make bench-gui` is within noise of the figure logged before the task. A slower result stops the task for the owner.
- [ ] Test `no_gfx_outside_draw`: no file under `system/gui/` but `draw_v1.HC` names a `gfx_` call (a grep in the task's script).
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 15B: `draw_v2` and the V2 GUI image

**Files:**
- Create: `system/gui/draw_v2.HC` (`draw.h` over `LIBG2`: one draw list of chrome fills and pane `COPY`s, a page-aligned asset for each pixel pane, `g2_submit` at the GUI's present, LOST handled by `g2_restore` and a full redraw), `system/gui/g2.h` (the HolyC32 mirror of `<cons32_g2.h>`: `Cons32G2Cmd` with `I16` and `U8` fields in the C layout, 40 bytes, and `Cons32G2List`, 20 bytes, with the constants and prototypes), `tests/integration/gui/session_v2.sh`
- Modify: `make/gui.mk` (`build/programs/GUI2` with `draw_v2.HC` and `build/libg2.o`; `build/gui-v2.img`; `test-gui-v2`), `spec/abi/libg2-v1.md` if the GUI shows a gap

**Interfaces:**
- Consumes: Tasks 2 to 8, 14 and 15A.
- Rules: N10 (pixel panes are assets; a scene pane shows "not available" on V2, and `GUI2` never calls `SceneLease`) and N11.

- [ ] Test `g2_layout`: a HolyC32 probe and a C probe report the same `sizeof` and field offsets for `Cons32G2Cmd` and `Cons32G2List`.
- [ ] Test `gui_v2_boots` (`session_v2.sh`, oracle sizes): `build/gui-v2.img` boots to the desktop on `--graphics v2` with no trap; FRAME_PUBLISHED rises; UPLOAD_REFUSALS and COMMIT_REFUSALS stay 0.
- [ ] Test `gui_v2_identity`: the three states of Task 15A are equal on the V1 machine running `GUI` and the V2 machine running `GUI2`, as checkpoints under `cons32-gfxdiff` (the session program of each image posts them).
- [ ] Test `gui_v2_text_pane` and `gui_v2_layout`: the `text_pane.sh` and `layout.sh` scripts pass on the V2 image, with the frame counts the V2 device gives recorded beside the V1 values and no pixel expectation changed.
- [ ] Test `gui_v2_pixel_pane`: a pane program that draws 100 frames into its pixel console is shown; each damaged rectangle reaches the asset and the next GUI frame shows it; the pane program is a LIBGFX pane session, unchanged.
- [ ] Test `gui_v2_scene_pane`: opening a scene pane on V2 shows the "not available" text in the pane, `SceneLessee()` stays 0 and the GUI runs on.
- [ ] Test `libgfx_unchanged`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 16: Full-screen lending in the V2 GUI, `vector.c` and the access check

**Files:**
- Create: `system/graphics/vector_v1.c` and `vector_v2.c` (the program's drawing over each library, ruling N9), `scripts/check-graphics-access.sh`, `scripts/graphics-v1-only.txt`, `tests/integration/gui/fullscreen_v2.sh`, `tests/kernel/programs/g2full.c` (a full-screen `LIBG2` program that restores after LOST)
- Modify: `system/gui/fullscreen.HC` and `draw_v2.HC` (lend, the held and returned events, `g2_restore` and the redraw on LOST, `GraphicsResume`), `system/graphics/vector.c`, `Makefile` (`build/programs/VECTOR2`, the V2 image's contents, `check` runs the script), `docs/coding-standard.md` (one bullet: graphics hardware is reached only through LIBGFX, `LIBG2` or the kernel's device layer; in its own commit, as the standard requires)

**Interfaces:**
- The script is Stage 8 Task 8's, with two changes: `system/libg2/` is an allowed set beside `system/libgfx/`, and the kernel's allowed files are those of Tasks 10 to 13 (`gfx_device*.c`, `graphics_bind.c`, `graphics_epoch.c`, `timing/graphics_wait.c`) in place of the save and VRAM files that are not built.
- `scripts/graphics-v1-only.txt` lists the programs that stay LIBGFX-only until the V1 stream or a V2 scene interface (owner decision D4, ruling N14): `system/lisp/device/` (the whole GFX family, not only scenes), `system/lisp/media/GFX.LSP`, `examples/lisp/maze-3d.lsp`, `maze-cute.lsp`, `avdemo.lsp` and the `maze-cute-*.c` helpers, `system/graphics/copblit.c`, `copper.c` and `logo.c`, `examples/lisp/robo-maze/`, `examples/lisp/robo-soccer/`, `examples/railball/`, `examples/graphics/guest/`, the LIBGFX fixtures under `tests/` (Stage 8 Task 8's fixture list, with `tests/benchmarks/`), and `system/gui/draw_v1.HC`, the V1 GUI's one graphics file.

- [ ] Test `fullscreen_v2`: the V2 GUI lends its screen to `g2full`; the hold key returns to the GUI, which gets LOST, restores and redraws its desktop (identity checkpoint against the desktop before the lend); `GraphicsResume` shows `g2full`'s picture again after its own restore (samples equal to a run without the hold).
- [ ] Test `fullscreen_v2_legacy`: a LIBGFX full-screen program on the V2 image, which does not call `GraphicsRestores`, is ended by the hold key and the GUI gets `0901xx03` and redraws.
- [ ] Test `vector_twins`: `VECTOR` on V1 and `VECTOR2` on V2 are equal at a checkpoint, and `VECTOR` on V1 gives the frame it gave before the split.
- [ ] Test `check_passes`, `check_catches` and `list_is_live`, as Stage 8 Task 8 states them, with `system/libg2/session.c` as the file where an access is allowed. `list_is_live` also greps the tree for `gfx_open`, `GFX-OPEN` (any case) and `GraphicsAcquire` outside `system/libgfx/`, `system/libg2/`, `kernel/` and the V2 builds of ruling N9, and fails when a hit is not covered by `graphics-v1-only.txt` or a listed entry matches nothing.
- [ ] Test `gui_v1_unchanged`: `make test-gui` and `fullscreen.sh` pass unedited on V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 17: The whole system on V2, measurements and the hand-off

**Files:**
- Modify: `make/gui.mk` (`bench-gui-v2`), `Makefile` (`test` and `test-slow` membership by ruling N12; `test-vcon-v2`, `test-pixels-v2`), `kernel/graphics.c` and `kernel/test/` (a test-kernel build switch that logs each `GraphicsAcquire` caller's program name; review M13), `tests/integration/kernel/no_v1_layer.sh`, `tests/gui/bench.sh` (an optional graphics argument), `tools/emulatorbench/main.odin` (a `LIBG2` workload in place of the Stage 6 placeholder, if it still names one), `spec/abi/libg2-v1.md`, `spec/abi/kernel-v9.md` and `spec/devices/mmio-v14.md` (status lines; any ruling the implementation corrected, in each file's Rulings table), `docs/research/perf-log.md`, `README.md`, `docs/superpowers/plans/2026-12-11-graphics-v2-handover.md` (the V2 stream's state)

**Interfaces:**
- Consumes: every earlier task.

- [ ] Test `system_v2`: `build/gui-v2.img` boots on the oracle sizes and on the minimum sizes, runs a shell pane, a Lisp pane and a pixel pane, lends to `g2full`, holds and resumes, with no kernel trap and no refusal counter above 0.
- [ ] Test `no_v1_layer` (the scope of ruling N14, and no more): on the V2 image's run of boot, the consoles, the desktop, a shell pane, a Lisp pane that draws nothing, a pixel pane whose program is a LIBGFX pane session, lending to `g2full`, the hold and the resume, the test kernel's log of `GraphicsAcquire` callers by program name holds only `GUI2` and `g2full`, so no LIBGFX hardware session opened. The programs of `graphics-v1-only.txt` are outside this test by owner decision D4, and `list_is_live` (Task 16) keeps that list complete.
- [ ] Test `vcon_pixels_v2`: `test-vcon-v2` and `test-pixels-v2` pass, kernel consoles being text-plane and RAM work (K20).
- [ ] Test `identity_all`: `make test-libgfx-identity` reports the LIBGFX programs' checkpoint counts unchanged and the twins': display 3, drawing 8, text 6, and the GUI's 3.
- [ ] Test `whole_suite_v1`: `make test-libgfx test-libgfx-video test-gfx-demos test-scene-lease test-gui test-lend test-kernel` pass with the V1 selection and no edit to their expectations.
- [ ] Measure, do not assert: `make bench-gui` and `bench-gui-v2`; the frame cost `g2_frame_status` reports for the desktop, for one typed character and for a full pixel pane; the submit's CPU edges for an unchanged 200-command list, for one touched command and for a rebuild (a wrap-safe clock, not timer 0); the two-copy text upload in edges a glyph; `bench-lend` on V1 beside the V2 hold and resume in edges and vertical blanks; `bench-emulator-v2`. Log them in `docs/research/perf-log.md` with the V1 figures beside them.
- [ ] Update the status lines, `README.md` (how to run the V2 system: `cons32-desktop --graphics v2 --tram-input-kib 512 --tram-map-kib 64 --disk build/gui-v2.img --disk-volatile build/kernel.c32n`) and the handover.
- [ ] `make test`, `make test-desktop`, then `PATH="/usr/bin:$PATH" make test-all` once before the stream is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
