<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 7: LIBGFX v3 and Its Two Drivers

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make `/SYS/LIB/LIBGFX.O` run every v1 and v2 call on either graphics device, add the
LIBGFX v3 calls, and have `make test` prove that the same calls compose byte-identical frames on
the V1 and the V2 machine.

**Architecture:** LIBGFX stays one object. A hardware session reads SYSTEM_FEATURES bit 3 at open
and records the driver in `gfx_state`. The V1 driver is today's code, untouched: each public entry
point that reaches the V1 engines gains one early branch to its V2 counterpart, and the shared
code (palettes, presentation, Display Copper, regions, glyph plane, damage, fixed point, pane
sessions) has no branch at all. The V2 driver is new files named `v2_*.c`, in layers: the device
header, the working-set layout and commit span, uploads, the batch that records transfers, the
scene builder with its residency plan, and the advanced calls. The proof is a host tool,
`cons32-gfxdiff`, that boots the same disk on a V1 and a V2 machine, stops both at guest
checkpoints and compares `cons32_video_compose` output. It is written second, so every later task
ends with identity checkpoints. No kernel file changes: screen lending, holds and the kernel's own
graphics accesses are Stage 8.

**Tech Stack:** C (the `compiler/` C99 subset) for LIBGFX and its fixtures, HolyC32 where a
fixture already is, Odin for the differential tool, POSIX sh, make.

**Spec:** [LIBGFX v3](../../../spec/abi/libgfx-v3.md) (all),
[the V2 frame builder](../../../spec/abi/libgfx-v3-frames.md) (all),
[peripherals v14](../../../spec/devices/mmio-v14.md) and its
[upload window](../../../spec/devices/mmio-v14-upload.md),
[command-list ISA v1](../../../spec/graphics/command-list-v1.md),
[pixel-processor ISA v1](../../../spec/graphics/pixel-processor-v1.md) (§V1 equivalence),
[LIBGFX v1](../../../spec/abi/libgfx-v1.md) and [v2](../../../spec/abi/libgfx-v2.md) for the calls
that keep their contract, [ADR 0038 §7](../../adr/0038-graphics-v2-contract.md). Master plan:
[Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on
[Stage 4](2026-12-10-graphics-v2-stage4-pixel.md) (whose test list builder, ruling D14, this stage
replaces with LIBGFX) and [Stage 6](2026-12-10-graphics-v2-stage6-hosts.md) (`--graphics v2`, the
size options, `ORACLE_CONFIG`, `inspect_gfx2`).

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| L1 | The driver layer is an early branch, not a table of function pointers. `gfx_state.driver` holds 1 or 2, and each driver-dependent public entry begins `if (GFX_V2()) { return gfx2_<name>(...); }` after the argument checks both drivers share. No V1 function is renamed or moved | A later move to a table is mechanical; the public ABI does not see the choice |
| L2 | The guest's device header for v14 is new, `compiler/runtime/include/cons32_gfx2.h`, with `CONS32_GFX2_*` register pointers, the bank and upload-window addresses and the constants. `cons32.h` gains `CONS32_SYSTEM_FEATURES` (`F005E018`), `CONS32_FEATURE_GRAPHICS_V2` (8) and `CONS32_IRQ_FRAME_START` (`0x200`). Only `system/libgfx/v2_*.c` includes the new header in this stage | The kernel (Stage 8) would need its own copy |
| L3 | The differential harness synchronises on guest checkpoints over the binary mailbox, which the kernel does not use. A checkpoint sends `47580000 + n` and waits, a frame at a time, until the host answers with the same word. The harness composes both machines while both wait, so neither draws past the checkpoint | A frame-count comparison would be wrong at once: the two devices publish on different blanks |
| L4 | The oracle run uses `--graphics v2 --tram-input-kib 512 --tram-map-kib 64`. A second run on the minimum sizes covers streaming and `CONS32_DEVICE_NO_SPACE`, and compares only the scenes that the minimum machine accepts | A scene that streams wrongly is seen only in the second run |
| L5 | Test fixtures that read CPU-mapped pixels (`PIXEL_640`, `PIXEL_1024` and the like) keep those asserts under `caps.driver == CONS32_GFX_DRIVER_V1`. On V2 the same points are checkpoints, compared by the harness. LIBGFX gets no pixel read call (item 16 of "What callers observe") | Absolute pixel values are asserted on V1 only; a defect shared by both drivers is caught by the V1 assert |
| L6 | A queue with more entries than one frame's transfer slots (63 while a scene shares the frame, 223 otherwise, against `CONS32_GFX_QUEUE_LIMIT` 256) is split into consecutive frames. `gfx_queue_submit` returns when the first COMMIT is written. As built (Task 7, accepted by the owner 2026-12-11 with spec ruling G17): the driver has no interrupt (ruling G12), so it cannot start the later frames itself. They are committed from the program's later LIBGFX calls: a flush (`gfx_flush`, `gfx_present`, `gfx_close`) waits for the rest of the queue and commits it, so its fence is the last frame, and `gfx_frame_wait` and `gfx_wait_frame` commit the last batch where the program has not flushed. `gfx_frame_wait` on the flush's fence waits for the last frame | A long queue lands over two to five frames; V1 lands it in one blank. That is frame timing, which the identity rule excepts. A program that makes no LIBGFX call after the submit leaves the tail undrawn |
| L7 | The V2 driver never uses the sequencer: `gfx_queue_try_seq` is a V1 path, `gfx_tile_upload_prepare` returns `CONS32_DEVICE_FAULT_UNAVAILABLE`, and `gfx_display_prepare` with its `gfx_prepared_*` calls stays shared code over the kept display stage | A prepared tile upload on V2 needs a sequencer endpoint v14 does not have |
| L8 | The bitmap allocator is V1's `bitmap.c` arithmetic over a base and a size that the driver supplies: scratch on V1, `gfx2_heap_base()` and `gfx2_heap_bytes()` on V2, which return `500000` and 1,048,576 here. Stage 8 changes only those two functions | Stage 8 needs a wider seam |
| L9 | `gfx2_residency_reset()` empties the residency table. It is called at open, when the scene lease changes hands and at `gfx_list_end`. Stage 8 adds the call for a screen that was lent and returned | A held program samples stale TRAM until Stage 8 |
| L10 | The V2 text font cache is 4,096 bytes of static storage in `v2_text.c`, 256 glyphs of 16 rows, with the 8-word loaded bitmap `gfx_state.font_glyphs` that V1 already keeps. Beside it is the 2,048-byte static image that a string is packed into before its upload | 6 KiB of RAM in every program that links LIBGFX: 4 KiB of font cache and 2 KiB of text image |
| L11 | A synchronous call that must wait sleeps in the kernel's `WaitFrame`. With interrupts off, or inside a `_begin` form's step, it returns `CONS32_DEVICE_BUSY` or `CONS32_DEVICE_PENDING` as the spec's row says. The driver enables no interrupt and installs no handler (ruling G12) | A wait costs up to one frame interval more than a source-9 wake would |
| L12 | The interim state between Task 1 and Task 4: `gfx_open` on a V2 machine returns `CONS32_DEVICE_FAULT_UNAVAILABLE` and touches no register. No commit ships a V2 open that writes a retired address | A bisect on a V2 machine sees the refusal for three commits |
| L13 | The five pixel programs are word tables in `v2_programs.c`, taken from the pixel-processor ISA's V1 equivalence table and from Stage 4's test builder, and written to slots 160 to 164 at open and after `gfx_list_end` | If Stage 4's builder used other slots, only the table's destination changes |
| L14 | A lessee and an owner disarm each other's started part inside any commit span (step 2 of the commit procedure). Neither waits for the other | None; the spec states it |
| L15 | `gfx_frame_status` under the V1 driver reports frame state 1 while the renderer or the Blitter is busy and 0 otherwise, the last three fences as the FRAME values at issue, start and flip, and zero cost words | A V1 caller reading "running" sees the Blitter too |
| L16 | The existing suites run twice by make target, not by an environment default: `test-libgfx`, `test-libgfx-video`, `test-gfx-demos` and `test-scene-lease` stay V1 and unedited, and four `-v2` targets pass the oracle options. `test-libgfx-identity` is the comparison. All five new targets join `make test` | If the V2 runs push `make test` past its budget they move to `test-slow`; the identity target stays |
| L17 | The asset heap is first-fit over `800000` to `VRAM_SIZE − 1` with 32 handles, the bitmap limit. A size is rounded up to a multiple of 4, and 0 is invalid. Handles carry a generation, as bitmap handles do | A program with more than 32 assets packs them into fewer extents |

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Maximum sizes: 1 MiB, 256 KiB, 256 KiB, 256 MiB. Each is a power of two.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite). Do not run `make test-selfhost`.
- LIBGFX and its fixtures are C99 inside the `compiler/` subset: no floating point, no `long long`, no VLAs. Sums that can pass 2^32 are kept as a pair of 32-bit words or bounded before they are added.
- The V2 driver touches no retired address: nothing in `F0000000–F004AFFF`, `F0100000–F0251FFF` or `F0265000–F026FFFF`, and none of the offsets `000`, `004`, `00C`, `014–024`, `040–07C`, `094`, `098`, `0A4–0AC`, `0B4`, `0B8`, `0C0–0EC`, `100–110` of `F005C000`.
- Registers, from `F005C000`: GFX_CONTROL `304` (bit 0 STOP, bit 1 ONCE), GFX_STATUS `308` (frame state bits 1:0, commit state bits 5:4, DEFERRED bit 8, front indices bits 12 and 13), COMMIT `30C`, COMMIT_SEQ `310`, COMMIT_RESULT `314`, COMMIT_COST `318`, FRAME_COMMIT `31C`, FRAME_STARTED `320`, FRAME_PUBLISHED `324`, FRAME_COST `328`, FRAME_REMAINING `32C`, UPLOAD_DEST `340`, UPLOAD_LENGTH `344`, UPLOAD_CONTROL `348` (1 OPEN, 2 ABORT), UPLOAD_STATUS `34C` (state bits 1:0, result bits 7:4), TRAM_INPUT_SIZE `360`, TRAM_MAP_SIZE `364`, TRAM_OUTPUT_SIZE `368`, VRAM_SIZE `36C`. FRAME is `008`, GRAPHICS_RELEASE `0B0`.
- Working banks: descriptors at `F0260000` (256 slots of 16 words), list at `F0264000` (1,024 words), upload window at `F0270000`. `BANK_COPY_EDGES` is 5,120.
- VRAM map: raster pages `000000` and `0C0000` (1024 modes) and `220000` and `2E0000` (640 modes); scene pages `180000` and `1CB000`; tile store `3A0000`; map store `3E0000`; scene staging `3F0000`; raster staging `400000`; bitmap heap `500000`; kernel reserve `600000–7FFFFF`; asset heap from `800000`.
- List bank: word 0 the owner gate, 1–511 the owner part ending `JUMP 512`, 512 the scene gate, 513–1,022 the scene part ending `JUMP 1023`, 1,023 `END`.
- Descriptor slots: 0 frame descriptor; 1 raster back, 2 raster front, 3–15 owner surfaces; 16–31 scene surfaces; 32–159 sprites; 160–164 programs; 165 the uniform block; 166–191 scene transfers; 192–254 owner transfers; 255 the gate record.
- Caps kept for each part: 2,048 decoded commands and 8,000,000 edges, half of `COMMAND_CAP` 4,096 and `FRAME_COST_MAX` 16,000,000.
- Uploads: chunks of at most 1,024 bytes; OPEN results 1 and 2 busy, 3 a library fault, 4 locked.
- The sprite budget is 393,216 candidate samples a scene.
- Constants in `<cons32_gfx.h>`: `CONS32_GFX_DRIVER_V1` 1, `CONS32_GFX_DRIVER_V2` 2, `CONS32_GFX_FLIP` 1, `CONS32_GFX_FRAME_STARTED` 1, `CONS32_GFX_FRAME_PUBLISHED` 2, `CONS32_GFX_LIST_REPEAT` 1, `CONS32_GFX_LIST_FLIP_RASTER` 2, `CONS32_GFX_LIST_FLIP_SCENE` 4.

## Review Focus

1. Nothing the V1 driver does changes: with the V1 selection every existing suite passes unedited, and `LIBGFX.O` built before and after each task draws the same frames (`test-libgfx`, `test-gfx-demos`, `test-gui`).
2. No list runs twice: every commit sets STOP before COMMIT and clears it only on an observed PENDING, and an XOR drawn once is applied once (Task 3 `xor_once`, Task 5 `logic_identity`).
3. The V2 driver never reads or writes a retired address: the V2 suites run under the v5.1 profile, where such an access is a refusal that ends the probe (every task).
4. Identity holds at every checkpoint, bytes and dimensions, for buffered and direct sessions, on the oracle sizes; and on the minimum sizes for every scene the minimum machine accepts (Tasks 4 to 11).
5. A wait never hangs on a lock that cannot clear: an upload under a free-running list returns `CONS32_GFX_REFUSED`, and every wait loop has an exit on `CONS32_DEVICE_CONFLICT` (Tasks 5 and 12).

---

### Task 1: The driver binding, the device header and `gfx_caps`

**Files:**
- Create: `compiler/runtime/include/cons32_gfx2.h`, `system/libgfx/driver.c`, `system/libgfx/caps.c`
- Modify: `compiler/runtime/include/cons32.h` (ruling L2), `compiler/runtime/include/cons32_gfx.h` (`Cons32GfxCaps`, `Cons32GfxFrame`, the constants, the prototypes of all new calls), `system/libgfx/internal.h` (`uint32_t driver` at the end of `GfxState`; `GFX_V2()`), `system/libgfx/session.c` (bind at open, clear at close), `Makefile` (`LIBGFX_NAMES` gains `gfx_caps`)
- Test: `tests/integration/kernel/libgfx/sessions.c` (extend), `tests/integration/kernel/libgfx-v2.sh` (new)

**Interfaces:**
- Produces:
  `typedef struct { uint32_t driver, tram_input, tram_map, tram_output, vram, asset_free, reserved[2]; } Cons32GfxCaps;`
  `typedef struct { uint32_t state, issued, started, published, cost, remaining, deferred, sprites_drawn, sprites_dropped, samples, streamed, reserved; } Cons32GfxFrame;`
  `Cons32DeviceStatus gfx_caps(Cons32GfxCaps *out);`
  `uint32_t gfx_driver_detect(void);` (1 or 2; reads SYSTEM_FEATURES once per call);
  `#define GFX_V2() (gfx_state.driver == CONS32_GFX_DRIVER_V2)`.
- `gfx_open` and `gfx_open_begin` call `gfx_driver_detect` after their argument checks. A pane session never calls it and leaves `driver` 0.

- [ ] Test `caps_v1`: in an open hardware session on a V1 machine `gfx_caps` gives `{1, 262144, 65536, 0, 0, 0, 0, 0}`. With no session it returns `CONS32_DEVICE_INVALID`, and with a NULL or unaligned pointer `CONS32_DEVICE_INVALID`. In a pane session it returns `CONS32_GFX_REFUSED`.
- [ ] Test `open_v2_interim` (`libgfx-v2.sh`, MCP with `--graphics v2`): `gfx_open(CONS32_GFX_BUFFERED_1024, 0)` returns `CONS32_DEVICE_FAULT_UNAVAILABLE`, the task still runs, and `video_inspect` shows `.v2.commit_seq == 0` and `.v2.control == 1` (ruling L12).
- [ ] Test `pane_binds_nothing`: `test-libgfx`'s pane suite passes on the V2 machine unedited (`libgfx_pane.sh` with the V2 options), since a pane session touches no graphics device.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: The differential harness

**Files:**
- Create: `tools/gfxdiff/main.odin`, `tools/gfxdiff/compare.odin`, `tests/integration/kernel/libgfx/checkpoint.h`, `tests/integration/kernel/libgfx-identity/shared.c` (the first identity program), `tests/integration/kernel/libgfx_identity.sh`
- Modify: `Makefile` (`build/cons32-gfxdiff`; `test-libgfx-identity`, added to `test`), `tests/integration/kernel/session.sh` (`finish` passes `${GRAPHICS_ARGS:-}` to `cons32-mcp`)

**Interfaces:**
- Consumes: `machine.init(..., config = ...)`, `machine.ORACLE_CONFIG`, `machine.frame_rgb`, `machine.frame_size`, `machine.run_vblanks`, `machine.send_mail`, `machine.receive_mail`, `machine.mount_disk_file`.
- Produces (host): `cons32-gfxdiff [--minimum] [--self] KERNEL.c32n DISK.img COUNT`. It boots the disk on a V1 machine and on a V2 machine (`ORACLE_CONFIG`, or the minimum sizes with `--minimum`; `--self` uses two V1 machines), and for n from 1 to COUNT runs each machine a vertical blank at a time until it posts `47580000 + n`, composes both, compares width, height and bytes, then answers both. It then expects `4758FFFF` from both. Exit 0 when all match; exit 1 with `checkpoint n: (x, y) v1 rrggbb v2 rrggbb` for the first difference, or with the checkpoint a machine failed to reach within 3,600 vertical blanks.
- Produces (guest): `static int32_t gfx_checkpoint(uint32_t n)` and `static void gfx_checkpoints_end(void)` in `checkpoint.h`: send the word through `CONS32_MAILBOX_SEND`, then `WaitFrame` until `CONS32_MAILBOX_RECEIVE` returns it.
- An identity disk is `system.img` with the program at `/BIN/TST/GFXID` and `/SYS/BOOT.CFG` holding `SESSION=/BIN/TST/GFXID`, as `libgfx_video.sh` builds its disk.

- [ ] Test `self_identity`: `cons32-gfxdiff --self` on `shared.c`, a V1-only program for now (palette, a direct fill, a glyph row, a region, a Display Copper list; four checkpoints), exits 0 with COUNT 4.
- [ ] Test `harness_sees_a_difference`: a variant built with `-DGFXID_SKEW`, which draws one pixel only when the mailbox answer's bit 16 is set, fails with `checkpoint 2: (7, 9)` when the harness is run with its test flag `--skew-second`, which sets that bit for the second machine only.
- [ ] Test `harness_counts`: COUNT 5 on the four-checkpoint program exits 1 naming checkpoint 5. A program that exits nonzero before `4758FFFF` exits 1.
- [ ] Test `session_args`: `GRAPHICS_ARGS='--graphics v2' sh libgfx_pane.sh ...` reaches the V2 machine (`video_inspect` `.device == 2`), and the unset variable leaves every script unchanged.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: The V2 core: working set, commit span, fences and the frame calls

**Files:**
- Create: `system/libgfx/v2_internal.h` (`Gfx2State`, the slot and word constants, every `gfx2_*` prototype), `system/libgfx/v2_set.c` (gates, the gate record, the frame descriptor, slot writes with word 3 last), `system/libgfx/v2_commit.c` (the span, PENDING, REFUSED), `system/libgfx/v2_fence.c` (stamps, started, published, waits), `system/libgfx/frame_calls.c` (`gfx_flush`, `gfx_frame_wait`, `gfx_frame_status` for both drivers)
- Modify: `Makefile` (`LIBGFX_NAMES`; `build/libgfx-core.o`, the same objects linked with the `gfx2_*` names of this task exported, for the probe only), `system/libgfx/internal.h` (include `v2_internal.h`)
- Test: `tests/integration/kernel/libgfx-v2/core.c` (new probe, linked against `build/libgfx-core.o`, run by `libgfx-v2.sh`)

**Interfaces:**
- Consumes: `cons32_gfx2.h`, `gfx_irq_save`, `gfx_irq_restore`, `WaitFrame`, `SceneLessee`.
- Produces:
  `Cons32DeviceStatus gfx_flush(uint32_t flags, uint32_t *fence);`
  `Cons32DeviceStatus gfx_frame_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms);`
  `Cons32DeviceStatus gfx_frame_status(Cons32GfxFrame *out);`
  `enum { GFX2_PART_OWNER, GFX2_PART_SCENE };`
  `void gfx2_set_init(void);` (disarms both gates, writes the trailing `JUMP`s, `END`, the frame descriptor and an empty gate record);
  `void gfx2_slot_write(uint32_t slot, const uint32_t *words);` (16 words, word 3 last);
  `Cons32DeviceStatus gfx2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);` (the four steps and the PENDING span; `CONS32_DEVICE_BUSY` where it cannot wait, `CONS32_DEVICE_IO` on REFUSED after disarming its own gate);
  `bool gfx2_started(uint32_t stamp);` `bool gfx2_published(uint32_t stamp);`
  `Cons32DeviceStatus gfx2_wait(uint32_t stamp, uint32_t event, uint32_t timeout_ms);`
  `Cons32DeviceStatus gfx2_idle(void);` (waits for frame state IDLE);
  `extern Gfx2State gfx2_state;`
- Gate words: armed `FENCE`; disarmed `JUMP 512` at word 0 and `JUMP 1023` at word 512. Gate record: word 0 owner armed, word 1 owner stamp, word 2 scene armed, word 3 scene stamp.
- A part's frame has started when `(FRAME_COMMIT − stamp) mod 2^32` is below 2^31.

The probe opens no session. It calls the `gfx2_*` layer directly, on a V2 machine, with the
kernel's graphics claim taken by `GraphicsAcquire`. `/SYS/LIB/LIBGFX.O` never exports those names.

- [ ] Test `set_layout`: after `gfx2_set_init` the probe reads the working banks back through the bus: list word 0 is `JUMP 512`, word 1 `JUMP 512` (the empty owner part), word 512 `JUMP 1023`, word 513 `JUMP 1023`, word 1,023 `END`; slot 0 words 0–3 are `00000000`, `000C0000`, `00180000`, `001CB000` and word 5 is 3; slot 255 is zero.
- [ ] Test `commit_once`: an armed owner part holding one `FILL` commits; COMMIT_SEQ becomes 1; GFX_CONTROL reads 3 right after the span and 2 after the PENDING span; after the frame starts it reads 3 again, FRAME_STARTED is 1 and FRAME_COMMIT is 1. Sixty vertical blanks later FRAME_STARTED is still 1.
- [ ] Test `xor_once`: a part holding an XOR `FILL` of colour `FF` over a zero page, committed once and left for 60 vertical blanks, leaves the page bytes `FF` (the checkpoint's composed pixel is palette entry 255, not entry 0).
- [ ] Test `disarm_after_start`: the next commit span clears gate word 0 to `JUMP 512` and gate-record word 0 to 0 before it arms again, and the stamp it writes is `COMMIT_SEQ + 1`.
- [ ] Test `merge_before_start`: two commits made inside one frame interval, owner then scene part, give COMMIT_SEQ 2 and one frame that runs both parts: FRAME_STARTED advances by 1 and both fills are visible at the checkpoint. The owner part's stamp stays 1.
- [ ] Test `refused_is_io`: a part whose first word is `41000000` makes `gfx2_commit` return `CONS32_DEVICE_IO`, leaves the gate disarmed, and COMMIT_REFUSALS is 1.
- [ ] Test `busy_without_sleep`: with interrupts off during a copy window `gfx2_commit` returns `CONS32_DEVICE_BUSY` and COMMIT_SEQ does not change.
- [ ] Test `frame_wait`: `gfx_frame_wait(f, CONS32_GFX_FRAME_STARTED, 0)` returns `CONS32_DEVICE_PENDING` before the blank and OK after it; `CONS32_GFX_FRAME_PUBLISHED` with timeout `0xffffffff` returns OK with FRAME_PUBLISHED at least the value read at the start; a fence of `issued + 1` returns `CONS32_DEVICE_INVALID`; after a GRAPHICS_RELEASE written before the start it returns `CONS32_DEVICE_CONFLICT`.
- [ ] Test `frame_status_v1`: on a V1 machine `gfx_frame_status` has cost and remaining 0 and state 0 with the engines idle (ruling L15); `gfx_flush(0, &f)` returns OK with f equal to FRAME; `gfx_frame_wait(f, CONS32_GFX_FRAME_STARTED, 0)` returns OK at once.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: Sessions, the batch and filled drawing

**Files:**
- Create: `system/libgfx/v2_session.c` (open, close, present, wait_frame, the direct page sync), `system/libgfx/v2_batch.c` (transfer and surface slot assignment, the running cost, the full-batch flush), `system/libgfx/v2_fill.c` (fill, pixel, hline, vline, rect, buffered bands, the window surface for a clip)
- Modify: `system/libgfx/session.c`, `present.c`, `fill.c`, `spans.c`, `raster.c` (one L1 branch at each public entry), `tests/integration/kernel/libgfx/*.c` (ruling L5 guards), `Makefile` (`test-libgfx-v2`)
- Test: `tests/integration/kernel/libgfx-identity/drawing.c`

**Interfaces:**
- Consumes: Task 3.
- Produces:
  `Cons32DeviceStatus gfx2_open(uint32_t mode);` `Cons32DeviceStatus gfx2_close(void);`
  `Cons32DeviceStatus gfx2_flush(uint32_t flags, uint32_t *fence);` (closes the batch and commits the owner part);
  `Cons32DeviceStatus gfx2_present(uint32_t *fence);`
  `typedef struct { uint32_t op, source, destination, src_xy, dst_xy, size, color, mode, end_xy; } Gfx2Transfer;`
  `Cons32DeviceStatus gfx2_record(const Gfx2Transfer *transfer);` (appends one command and one descriptor, flushing first when the batch is full, without a flip);
  `uint32_t gfx2_surface(const GfxSurface *surface, uint32_t format);` (a slot from 3 to 15 for this batch, 0 when none is left, which makes the caller flush);
  `uint32_t gfx2_window(const GfxBox *clip);` (the role-1 window surface of the session clip, or slot 1 for the whole page);
  `uint32_t gfx2_cost(const Gfx2Transfer *transfer);` (`1 + 32 + 8 × H + 2 × T`, 0 for an empty one).
- Open order: the kernel claim as v1, GRAPHICS_RELEASE, `gfx2_idle`, RASTER, `gfx2_set_init`, the five programs (Task 8 fills them; zero until then), then one empty frame with the frame descriptor naming the mode's raster pair and the scene pair, flags 3.
- A direct session flips at every flush, and its next owner part starts with one replace `COPY` from slot 2 (role 3) to slot 1 over the bounding box of the previous frame's drawing.
- Fences: a buffered session's `gfx_present` returns its count of raster publications from 1. A direct session's returns FRAME at publication.

- [ ] Test `open_close_v2`: `gfx_open(CONS32_GFX_BUFFERED_1024, 0)` returns OK on a V2 machine, `gfx_caps` gives `{2, 524288, 65536, 32768, 16777216, 8388608, 0, 0}` on the oracle sizes, FRAME_PUBLISHED is 1 after the open and `gfx_close` leaves GFX_CONTROL bit 0 set, frame state IDLE and the seven saved display registers restored.
- [ ] Test `identity_fills` (`drawing.c`, eight checkpoints, each mode in turn: buffered 1024, buffered 640, direct 1024, direct 640): a full-page fill, a clipped fill that the clip cuts on all four sides, `gfx_pixel` at each corner, `gfx_hline` and `gfx_vline` of length 1 and of the page, `gfx_rect` of 1 × 1, 2 × 2 and 300 × 200 in XOR (each perimeter pixel once), and `gfx_buffered_bands` of 3 spans. `cons32-gfxdiff` exits 0.
- [ ] Test `direct_one_raster`: in a direct session, two fills separated by a `gfx_flush` and a third after a `gfx_wait_frame` are all visible at the checkpoint after `gfx_present`: the sync `COPY` kept the first on both pages.
- [ ] Test `present_fence`: three presents in a buffered session return 1, 2 and 3. Under the V1 driver the same program's values only increase.
- [ ] Test `batch_full`: in a buffered session 300 one-pixel fills with no flush between them return OK each. A frame holds 223 transfers without a scene, so COMMIT_SEQ has advanced by 1 before the present, the raster front index (GFX_STATUS bit 12) has not changed (ruling F8), and the checkpoint after `gfx_present` matches V1.
- [ ] Test `v1_suite_on_v2`: `make test-libgfx-v2` runs `libgfx.sh` with the V2 options; the session and drawing probes pass with their pixel asserts guarded (ruling L5). Probes for calls not yet ported are skipped by a probe argument and enabled by the task that ports them.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: Uploads, bitmaps, blits, lines and `gfx_raster_copy`

**Files:**
- Create: `system/libgfx/v2_upload.c` (chunks, OPEN results, retry, the drain wait before a commit), `system/libgfx/v2_blit.c` (bitmaps as VRAM surfaces, blit, key, expand), `system/libgfx/v2_line.c`, `system/libgfx/v2_raster_copy.c`
- Modify: `system/libgfx/bitmap.c` (ruling L8: base and size from the driver), `blit.c`, `blit_v2.c`, `line.c`, `raster_copy.c`, `transfer.c`, `logic.c` (L1 branches)
- Test: `tests/integration/kernel/libgfx-identity/transfers.c`, `tests/integration/kernel/libgfx-v2/upload.c`

**Interfaces:**
- Consumes: Tasks 3 and 4; `gfx_blit_clip`, `gfx_expand_resolve`, `gfx_line_setup` (shared validation and clipping).
- Produces:
  `Cons32DeviceStatus gfx2_upload(uint32_t vram, const uint8_t *bytes, uint32_t length, uint32_t *done);` (word-aligned whole words; sleeps on results 1 and 2; on result 4 waits for frame state IDLE and retries, or returns `CONS32_GFX_REFUSED` in list mode with a repeating list; `CONS32_DEVICE_IO` on result 3);
  `Cons32DeviceStatus gfx2_upload_step(uint32_t vram, const uint8_t *bytes, uint32_t length);` (one chunk, never sleeps: `CONS32_DEVICE_BUSY` or OK);
  `Cons32DeviceStatus gfx2_uploads_drained(void);`
  `uint32_t gfx2_heap_base(void);` `uint32_t gfx2_heap_bytes(void);`
  `uint32_t gfx2_stage(uint32_t bytes);` (a word-aligned extent of raster staging for this batch, or 0 when the batch must flush first).
- A chunk is one OPEN and one block store of at most 256 words to `F0270000`, with interrupts off.
- `gfx_raster_copy` uploads its rows to raster staging and records one replace `COPY`. A route that changed returns `CONS32_DEVICE_CONFLICT` before any upload.
- A line whose window-relative end point leaves the signed 16-bit range is stepped by the driver under the v11 rule and recorded as one `FILL` per clipped run.

- [ ] Test `upload_chunks`: 4,100 bytes to a bitmap arrive in 5 chunks (UPLOAD_REFUSALS stays 0, and the host reads the bytes back from VRAM space 0 at `500000` in a saved snapshot); a row shorter than its stride is zero-padded inside the stride.
- [ ] Test `upload_busy_and_locked`: with interrupts off during a copy window `gfx_bitmap_upload` returns `CONS32_DEVICE_BUSY` and writes nothing. An upload to a bitmap that the batch names is flushed first and lands after the recorded blit (the checkpoint shows the old bitmap's pixels in the blit). An upload while the driver's own frame runs succeeds after that frame publishes, with UPLOAD_REFUSALS above 0.
- [ ] Test `identity_blits` (ten checkpoints): `gfx_blit` bitmap to raster, raster to bitmap and raster to raster with a forward and a backward overlap; `gfx_blit_key`; each of the four logic modes for a blit and a fill; `gfx_expand` clipped on the left by 3 pixels with an opaque and a transparent background; a blit with a source clipped by the bitmap's edge.
- [ ] Test `identity_lines` (four checkpoints): the eight octants, a line clipped by the session clip, a line of one pixel, and a line from (−40,000, 10) to (40,000, 700), which takes the stepped path.
- [ ] Test `identity_raster_copy`: a 37 × 5 rectangle at an odd x, the full page of a 640 mode, and a copy clipped by the session clip.
- [ ] Test `bitmap_free_waits`: `gfx_bitmap_free` of a bitmap named by the open batch returns OK after flushing (COMMIT_SEQ advances), and the handle's generation changes as in v1.
- [ ] Test `logic_identity_cpu_paths`: the drawing that V1 does on the CPU (`gfx_plot`, `gfx_span_logic`, a short XOR hline) matches the Blitter's bytes at a checkpoint in each logic mode.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 6: Raster text

**Files:**
- Create: `system/libgfx/v2_text.c`
- Modify: `system/libgfx/text.c`, `text_queue.c` (L1 branches; `gfx_font_reload` clears the V2 cache too)
- Test: `tests/integration/kernel/libgfx-identity/text.c`

**Interfaces:**
- Consumes: `gfx2_stage`, `gfx2_upload`, `gfx2_record`, `GFX_FONT_LOADED`.
- Produces: `Cons32DeviceStatus gfx2_text(int32_t x, int32_t y, const uint8_t *glyphs, uint32_t count, uint32_t fg, uint32_t bg);` and its step form used by `gfx_text_begin`.
- The image is `4 × ceil(n / 4)` bytes a row and 16 rows, packed from the RAM cache. In a logic mode other than replace, opaque text is a `FILL` of the box and then a transparent `EXPAND`.

- [ ] Test `identity_text` (six checkpoints): a 1-glyph, a 5-glyph and a 128-glyph string; opaque and transparent; clipped on the left inside a glyph; XOR opaque text drawn twice (the second restores the page); text after `gfx_font_reload` with a changed Font RAM glyph.
- [ ] Test `font_cache`: a glyph's rows are read from Font RAM once per open: a Font RAM write without `gfx_font_reload` does not change later text, on both drivers.
- [ ] Test `text_limit`: 129 glyphs return what v2 returns on V1, on both drivers.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 7: The queue

**Files:**
- Create: `system/libgfx/v2_queue.c`
- Modify: `system/libgfx/queue.c` (L1 branches; the V1 scratch extent is not allocated under V2)
- Test: `tests/integration/kernel/libgfx-identity/queue.c`

**Interfaces:**
- Consumes: Tasks 4 and 5.
- Produces: `Cons32DeviceStatus gfx2_queue_add(const Gfx2Transfer *transfer);` `Cons32DeviceStatus gfx2_queue_submit(uint32_t flags);`. Entries are held in RAM apart from the batch, one transfer each, with no banding.
- `gfx_queue_submit(0)` appends to the batch and flushes without waiting. `CONS32_GFX_AT_VBLANK` holds the entries for the frame after the batch's frame, which the driver starts itself.

- [ ] Test `identity_queue` (four checkpoints): a queue of 8 mixed entries submitted with 0; the GUI's pattern, a queue submitted `CONS32_GFX_AT_VBLANK` followed by `gfx_present`, whose entries land on the page the flip frees; a queue of 256 fills (ruling L6); a scene submitted while a queue waits.
- [ ] Test `queue_limits`: the 257th `gfx_queue_add` returns what v1 returns, on both drivers. `gfx_frame_wait` on the fence of a 256-entry submit returns OK only after the last frame is published (FRAME_PUBLISHED has advanced by at least 2).
- [ ] Test `no_blitwait`: the V2 probes never call `BlitWait`; the timing probe's `BlitWait` section is guarded by `caps.driver`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 8: Scenes that fit: stores, the budget, programs and the band body

**Files:**
- Create: `system/libgfx/v2_scene.c` (the scene record, submit, poll, wait), `system/libgfx/v2_budget.c`, `system/libgfx/v2_programs.c` (ruling L13), `system/libgfx/v2_scene_build.c` (surfaces 16–31, uniforms in slot 165, painter's order, `BANDS` and `ENDB`), `system/libgfx/v2_residency.c` (the table and the resident plan), `system/libgfx/v2_stores.c` (`gfx_tile_upload`, `gfx_map_upload`, the odd map entry)
- Modify: `system/libgfx/scene.c`, `scene_descriptors.c`, `scene_memory.c`, `prepared.c` (L1 branches; ruling L7)
- Test: `tests/integration/kernel/libgfx-identity/scene.c`, `tests/integration/kernel/libgfx-v2/scene.c`

**Interfaces:**
- Consumes: Tasks 3 to 5; Stage 4's `tests/components` list builder as the reference for command words.
- Produces:
  `Cons32DeviceStatus gfx2_scene_submit(uint32_t *fence);`
  `Cons32DeviceStatus gfx2_scene_poll(uint32_t fence);`
  `uint32_t gfx2_budget(const Gfx2Scene *scene, Gfx2Painter *painter, uint32_t *samples, uint32_t *dropped);` (as built: it returns the count drawn and, in the same walk over the record, lists the accepted sprites by priority in `painter`, sums their samples and rows and lists their tile runs as needs. The first form, over a `[128][16]` array with an accepted bitmap, cost four walks a submit);
  `typedef struct { uint32_t space, source, bytes, offset, used; } Gfx2Extent;`
  `typedef struct { uint32_t transfers, loads; bool crowded; Gfx2Extent load[26]; } Gfx2Plan;` (as built: `transfers` is the scene transfers taken, the staged map entries on entry and the loads' added on return, two for a run that wraps; `crowded` marks a refusal for want of transfers);
  `enum { GFX2_PLAN_RESIDENT, GFX2_PLAN_STREAMED, GFX2_PLAN_REFUSED };`
  `uint32_t gfx2_plan(Gfx2Plan *plan);` over the needs that `gfx2_needs_begin` and `gfx2_need` listed (Task 9 adds the streamed result; here anything that does not fit is `GFX2_PLAN_REFUSED`);
  `void gfx2_residency_reset(void);`
  The owner accepted the Task 8 rulings on 2026-12-11: LIBGFX v3 G18 to G21, frame builder F14 to F16, the interim residency and the decoded-command cap as a `CONS32_DEVICE_NO_SPACE` case.
  As built, in `system/libgfx/v2_scene.h`: `Gfx2Scene` (the record, with each sprite's cost, rows, tile range, kind and dirty bit), `gfx2_need_run`, `gfx2_plan_done`, `gfx2_residency_touch`, `gfx2_residency_layout`, `Gfx2Part` and `GFX2_PART_BOTH`.
- The band height is the largest h with `Wp × h ≤ TRAM_OUTPUT_SIZE`, at most the scene height and at most 1,024: 51 rows for a 640-wide scene on a 32,768-byte buffer, ten bands at 480 rows.
- Painter's order: the backdrop, then for priority 3 down to 0, BG1 if it has that priority, BG0, then that priority's accepted sprites from the highest index to the lowest.
- A map upload that starts or ends on an odd entry sends that entry to scene staging; a `COPY` at the head of the next scene part places its two bytes.

- [ ] Test `budget_rule` (guest unit probe, both drivers through `gfx_frame_status`): 128 sprites of 64 × 64 fully inside the viewport give 96 drawn and 32 dropped with 393,216 samples; a sprite that reaches the budget exactly is accepted; a sprite clipped away entirely costs 0 and counts as drawn; a disabled sprite costs 0; the affine box of words 8 and 9 is used for an affine sprite. The V1 driver reports the same three numbers from the V1 registers.
- [ ] Test `identity_scene` (ten checkpoints, oracle sizes): the backdrop alone; BG0 with scroll; BG1 affine with wrap; both layers at each of the four priority orders with sprites of every priority; 128 sprites with flips; affine sprites; a scene of 320 × 240 composed in a window by `gfx_scene_compose`; a scene and a present recorded in that order; `gfx_sprites_disable`; a map upload of entries 1 to 4 (odd start, even end) followed by a scene.
- [ ] Test `scene_admission`: a second `gfx_scene_submit` before the first frame has started returns `CONS32_DEVICE_BUSY`; `gfx_scene_poll` returns PENDING until publication and then OK; `gfx_scene_wait` returns OK.
- [ ] Test `resident_reuse`: the second submit of the same scene issues no `LOAD` (FRAME_COST of the second frame is lower than the first's by the loads' cost, and the frame status `streamed` word is 0).
- [ ] Test `tile_upload_prepare_v2`: returns `CONS32_DEVICE_FAULT_UNAVAILABLE` and writes nothing; `gfx_display_prepare` works as on V1.
- [ ] Test `block_tile_write_refused`: a `MOVER` to `F0200000` through `cons32_block.h` on a V2 machine is a device refusal, and the probe reports it without ending (it sets the refusal flag as the v1 profiled transfers do).
- [ ] Implement.
- [ ] `make test`; commit.

### Task 9: Residency under pressure: eviction, streaming and refusal

**Files:**
- Create: `system/libgfx/v2_stream.c` (groups, the band body with loads between groups, load-only frames)
- Modify: `system/libgfx/v2_residency.c`, `v2_scene_build.c`, `tests/integration/kernel/libgfx_identity.sh` (the `--minimum` run)
- Test: `tests/integration/kernel/libgfx-identity/scene_small.c`, `tests/integration/kernel/libgfx-v2/residency.c`

**Interfaces:**
- Consumes: Task 8.
- Produces: `gfx2_plan` returning all three results; `Gfx2Plan` gains `groups`, `group_first[]` and `load_frames`.
  As built: `uint32_t gfx2_plan(Gfx2Plan *plan, const Gfx2Scene *scene, const Gfx2Painter *painter);`
  and `typedef struct { uint32_t transfers, loads, load_frames, groups; uint8_t group_first[27], group_item[27]; Gfx2Extent load[26]; } Gfx2Plan;`
  (`crowded` is gone: a plan with too few transfers has `load_frames` set instead). A resident
  plan has `groups` 0. `group_item[g]` is group g's first item of painter's order. The needs
  list moved to `v2_needs.c` (`gfx2_needs`, `gfx2_needs_fit`, `gfx2_need_pieces`, and
  `gfx2_range_inside` in `v2_scene.h`), the `LOAD`s to `v2_loads.c` (`gfx2_part_loads`), and
  `v2_stream.c` has `gfx2_stream_plan`, `gfx2_stream_run` and `gfx2_stream_body`. The frames
  that only load are committed by `v2_scene.c`, which plans again after each.
  `gfx2_scene_build` shares its state, `Gfx2Build`, with the streamed body through
  `gfx2_build_background` and `gfx2_build_sprite`. A streamed frame ends with
  `gfx2_residency_reset`. Rulings: frame builder F17 to F19 and LIBGFX v3 G22, pending the
  owner's acknowledgement.
  Task 9P (inserted, as built): a streamed frame loads in each band only the rows that another
  group wrote other bytes over, and the rest once before `BANDS`; what it loaded once is entered
  in the residency table after the frame. `v2_stream.c` keeps each group's extents in a
  `Gfx2Layout` (`groups`, `first[27]`, `extent[26]`), and the new `v2_stream_rows.c` makes the
  plan's loads of it: `uint32_t gfx2_stream_rows(Gfx2Plan *plan, const Gfx2Layout *layout);`
  and `void gfx2_stream_committed(void);`. `plan->load[group_first[g]]` up to the next group's
  first are group g's loads in every band, and those from `group_first[groups]` on come once.
  `gfx2_stream_run` lost its plan argument. `v2_residency.c` gained
  `void gfx2_residency_keep(const Gfx2Extent *kept, uint32_t count);`, which resets the table
  and enters the ranges, and `bool gfx2_residency_holds(const Gfx2Extent *range);`. Ruling:
  frame builder F20, pending the owner's acknowledgement. `gfx_map_upload` counts the places
  its odd entries need before it stages either (LIBGFX v3 item 9).
- Units: a background's whole 1,024-tile block, 32,768 bytes of input TRAM; its whole map, `2 × mw × mh` bytes of map RAM; a sprite's run of `W × H` tiles modulo 8,192, loaded as two pieces placed end to end when it wraps; a row table of `4 × k × height` bytes.
- Refused: a group of one item that does not fit, more than 26 loads in the band body, a scene part past word 1,022, more than 2,048 decoded commands, or a cost above 8,000,000 edges.

- [ ] Test `evict_lru`: on the minimum sizes, scenes A (BG0 block 0) and B (BG0 block 1) alternate; each fits, each submit loads one block, and the frames match the oracle-size machine's at the checkpoints.
- [ ] Test `identity_streamed` (`--minimum`, four checkpoints): two backgrounds on different tile blocks plus 16 sprites on a third block compose the same frame as V1; `gfx_frame_status` reports `streamed` 1 and a FRAME_COST above the resident plan's.
- [ ] Test `no_space`: a 128 × 128 map on 16,384 bytes of map RAM makes `gfx_scene_submit` return `CONS32_DEVICE_NO_SPACE`; nothing of the scene is drawn; a fill recorded before it is still presented (the checkpoint equals a V1 run of the fill alone, which the program draws when `caps.tram_map` is below 32,768).
- [ ] Test `load_only_frames`: a scene whose missing extents need 30 loads commits one frame that only loads and then the scene's frame: FRAME_STARTED advances by 2 and the checkpoint matches.
- [ ] Test `sprite_run_wraps`: a sprite whose tiles run from 8,190 to 8,193 modulo 8,192 draws as on V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 10: The scene Copper as row tables

**Files:**
- Create: `system/libgfx/v2_rowtab.c`
- Modify: `system/libgfx/copper.c`, `copper_progress.c` (L1 branch for the scene domain only; the display domain stays shared code), `v2_scene_build.c` (`ROWTAB` enable and disable around a layer's `DRAW`; the backdrop program reads U0)
- Test: `tests/integration/kernel/libgfx-identity/copper.c`

**Interfaces:**
- Consumes: Tasks 8 and 9; the committed scene-domain list that `gfx_copper_commit` keeps in RAM.
- Produces: `uint32_t gfx2_rowtabs(Gfx2RowTable tables[3]);`, which builds at most three tables: the backdrop (1 word a row, U0), BG0 (1 word, U16), and BG1 (1 word for BG1_SCROLL alone, else 8 words, U16 to U23, with U17 holding LAYER on every row). Each is uploaded to scene staging and loaded into input TRAM as a residency extent.
- Row y holds the values in force on V1 row y. A move below the viewport writes nothing. An empty or disabled list builds no table.

- [ ] Test `identity_scene_copper` (six checkpoints): a backdrop gradient of 480 moves; `system/graphics/copper.c`'s BG0 scroll wave; BG1 matrix moves that tilt the plane from row 100; BG1_SCROLL alone; a list with moves on rows 0, 479 and 600 of a 480-row scene; the list disabled again by `gfx_copper_disable`.
- [ ] Test `display_copper_shared`: a display-domain list gives the same frame on both drivers (a checkpoint), and `gfx_copper_commit` under V2 returns OK within 3 vertical blanks with no frame running.
- [ ] Test `display_copper_during_frame`: committed while a 2-interval frame runs, the list goes live at that frame's publication (item 14 of "What callers observe"); the checkpoint after it matches V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 11: Scene sessions and sharing the set

**Files:**
- Modify: `system/libgfx/scene_session.c` (L1 branches), `v2_scene.c`, `v2_commit.c` (the lease test inside the span; who writes SCENE_SIZE and each flip bit), `v2_residency.c` (the table moves with scene authority), `Makefile` (`test-scene-lease-v2`)
- Test: `tests/kernel/programs/scenepane.c` (ported off the V1 registers it reads: `gfx_frame_status` and `gfx_scene_poll` in their place), `tests/integration/kernel/scene_lease.sh` (parameterised), `tests/integration/kernel/libgfx-identity/lease.c` with `lessee.c`

**Interfaces:**
- Consumes: the kernel's `SceneLease`, `SceneReturn`, `SceneLessee` (unchanged).
- Rules: while a lease is held the owner writes only words 0–511, slots 1–15 and 192–254 and its bits of slot 0, and issues no TRAM transfer; the lessee writes words 512–1,022 and slots 16–191. The lessee's uploads go to the tile store, the map store and scene staging; the owner's to raster staging and the bitmap heap. When the lease returns, the owner disarms the scene gate in its next commit span unless it submits a scene.

- [ ] Test `identity_lease` (four checkpoints): an owner that presents a raster with a key window while a lessee submits scenes; the lessee's scene and the owner's flush made inside one frame interval land in one frame (FRAME_STARTED advances by 1); the lease returned and the owner's own scene shown; the lessee ended by `TaskKill` with its scene part armed, after which the owner's next present still publishes.
- [ ] Test `lessee_refusals`: a scene session returns `CONS32_DEVICE_BUSY` from `gfx_list_begin`, and its drawing calls return what v2 returns.
- [ ] Test `release_conflict`: after the owner's `gfx_close` writes GRAPHICS_RELEASE, the lessee's pending `gfx_frame_wait` returns `CONS32_DEVICE_CONFLICT`, and its scene part runs with the next commit.
- [ ] Test `scene_lease_v2`: `make test-scene-lease-v2` passes; `make test-scene-lease` passes unedited in behaviour on V1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 12: Advanced access: assets and list mode

> **Owner amendment 2026-12-11 ([ADR 0038 §10](../../adr/0038-graphics-v2-contract.md)).** This task starts the **V2 library**, a separate static library that a program links instead of LIBGFX. Its calls are the eleven below. It has no V1 driver: its open reads SYSTEM_FEATURES bit 3 and fails with `CONS32_DEVICE_FAULT_UNAVAILABLE` on a V1 machine, so `advanced_v1.c` is not written and the `advanced_v1` test becomes `v2_library_on_v1` (the open fails and changes nothing). The V2 library may link the V2 driver's internal objects; LIBGFX does not export these calls. The brief settles the library's name and make target.

**Files:**
- Create: `system/libgfx/v2_asset.c` (first-fit over `800000` to `VRAM_SIZE − 1`, word aligned, 32 handles), `system/libgfx/v2_list.c`, `system/libgfx/advanced_v1.c` (the eleven calls returning `CONS32_DEVICE_FAULT_UNAVAILABLE` under V1)
- Modify: `Makefile` (`LIBGFX_NAMES`), `system/libgfx/v2_batch.c` and `v2_scene.c` (`CONS32_DEVICE_BUSY` in list mode)
- Test: `tests/integration/kernel/libgfx-v2/list.c`

**Interfaces:**
- Produces: `gfx_asset_alloc`, `gfx_asset_free`, `gfx_asset_address`, `gfx_asset_upload`, `gfx_list_begin`, `gfx_list_words`, `gfx_list_slot`, `gfx_list_commit`, `gfx_list_result`, `gfx_list_stop`, `gfx_list_end`, with the signatures of [LIBGFX v3](../../../spec/abi/libgfx-v3.md#advanced-access).
- List mode gives the program all 1,024 list words and slots 1 to 254. `gfx_list_words` refuses a range past word 1,023, and `gfx_list_slot` refuses slots 0 and 255, with `CONS32_DEVICE_INVALID`. `gfx_list_begin` zeroes the list bank, so an unwritten list is `END`. `gfx_list_commit` writes GFX_CONTROL 0 for `CONS32_GFX_LIST_REPEAT` after the observed PENDING, and 2 otherwise. `gfx_list_end` runs `gfx2_set_init` again and rewrites the programs.

- [ ] Test `advanced_v1`: each of the eleven calls returns `CONS32_DEVICE_FAULT_UNAVAILABLE` on a V1 machine and changes nothing.
- [ ] Test `asset_heap`: on the oracle sizes `gfx_caps` reports 8,388,608 free; an allocation of 0 bytes returns `CONS32_DEVICE_INVALID`, and one of 6 bytes takes 8; 8,388,612 bytes returns `CONS32_DEVICE_NO_SPACE`; on a fresh heap two allocations of 65,536 return addresses `800000` and `810000`; freeing everything restores 8,388,608; the 33rd live allocation returns `CONS32_DEVICE_NO_SPACE` (ruling L17).
- [ ] Test `list_once`: a raw list of one `FILL` to a role-1 surface with `CONS32_GFX_LIST_FLIP_RASTER` shows the fill at a checkpoint and runs once (FRAME_STARTED advances by 1 over 60 vertical blanks).
- [ ] Test `list_repeat`: with `CONS32_GFX_LIST_REPEAT` FRAME_STARTED advances every blank; an upload to an asset the list's surface names returns `CONS32_GFX_REFUSED` at once; an upload to a spare asset succeeds; `gfx_asset_free` of the named asset returns `CONS32_DEVICE_BUSY`; `gfx_list_stop` returns with frame state IDLE and GFX_CONTROL bit 0 set.
- [ ] Test `list_refused`: a list whose first word is `41000000` makes `gfx_list_commit` return `CONS32_DEVICE_INVALID`; `gfx_list_result` gives code 1 and index 0; the previous list stays in force.
- [ ] Test `list_mode_gates`: during list mode `gfx_fill`, `gfx_scene_submit`, `gfx_queue_submit` and `gfx_present` return `CONS32_DEVICE_BUSY`, while `gfx_palette_set` and `gfx_caps` work. After `gfx_list_end` a scene reloads its tiles (the frame carries `LOAD`s again) and draws as before.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 13: Both devices in `make test`, the demos and the measurements

**Files:**
- Modify: `Makefile` (`test-libgfx-video-v2`, `test-gfx-demos-v2`; `test` gains `test-libgfx-v2`, `test-libgfx-video-v2`, `test-gfx-demos-v2`, `test-scene-lease-v2` beside `test-libgfx-identity`), `tests/integration/kernel/libgfx_video.sh` and `tests/integration/graphics-guest.sh` (an optional trailing graphics argument), `tests/integration/kernel/libgfx-v2.sh` (the Task 1 interim test is deleted), `tools/emulatorbench/main.odin` (the Stage 6 "need the LIBGFX V2 driver" message is deleted), `spec/abi/libgfx-v3.md` and `spec/abi/libgfx-v3-frames.md` (status lines; any ruling this stage corrected), `docs/research/perf-log.md`
- Test: the targets themselves

**Interfaces:**
- Consumes: every earlier task; Stage 6's `bench-emulator-v2`.
- Fixtures that still read V1 registers or graphics memory and are not ported here run on the V1 selection only: `tests/integration/kernel/gfx-seq/client.c`, `tests/integration/graphics/prepared_lease.c`, `examples/graphics/guest/prepared.c`, `tests/integration/kernel/device-profile.c`. Stage 8 lists them for the cut-over.

- [ ] Test `libgfx_video_v2`: `libgfx_video.sh` with the V2 options produces a monitor PPM and a desktop PPM that are equal, 2,359,312 bytes, with the five pixel values the V1 run asserts (`101820`, `f9e79f`, `3282b8`, `e16055`, `101820`).
- [ ] Test `gfx_demos_v2`: the guest demo's export on the V2 machine equals `build/graphics-export.ppm` of the V1 machine, byte for byte, at a vertical blank where both have published the same demo frame (the demo posts a checkpoint and the script drives `cons32-gfxdiff`).
- [ ] Test `identity_all`: `make test-libgfx-identity` runs every identity program on the oracle sizes and `scene_small.c` with `--minimum`, and reports the checkpoint count of each: drawing 8, transfers 17, text 6, queue 4, scene 10, scene_small 4 or more, copper 6, lease 4.
- [ ] Test `whole_suite_v1`: `make test-libgfx test-libgfx-video test-gfx-demos test-scene-lease test-gui test-railball test-robo-soccer` pass with the V1 selection and no edit to their scripts' expectations.
- [ ] Measure, do not assert: `make bench-emulator-v2`, `make bench-gfx-text` and `make bench-gui` on V1 before and after the stage, and the two emulator workloads on V2. Log the figures, the frame costs `gfx_frame_status` reports for the soccer duel and the 1024 × 768 panel, and the upload rate in edges a byte, in `docs/research/perf-log.md`.
- [ ] Update the two specifications' status lines to "Implemented by Stage 7" and correct any ruling the implementation showed to be wrong, each in the Rulings table of its file.
- [ ] `make test`, then `PATH="/usr/bin:$PATH" make test-all` once before the stage is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
