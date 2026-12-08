<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Mixed-Mode Graphics (Plan G1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add the ADR 0013 graphics device to CONS-32:
- a 1024 × 768 raster mode beside the unchanged 640 × 480 one;
- a tile and sprite scene engine with two backgrounds (one affine), 128 sprites up to 512 × 512 and a budgeted, double-buffered render published at virtual vertical blank;
- keyed, clipped and scaled scene presentation, built in one C composition path that SDL and the headless export share.

**Architecture:**
- **Hardware model.** Device state and every rendered pixel come from new C17 files `hardware/devices/video_*.c`. They work on a graphics block appended to the canonical device array.
- **Odin.** The host routes the new bus window, schedules edges, presents in SDL and writes PPM files. It never draws.
- **Composition.** `cons32_video_compose` is the single path from device state to RGB. The Odin text drawing moves into it.

**Tech Stack:** C17 (Apple clang), Odin `dev-2026-06`, SDL2, POSIX sh, jq, and `cons32cc` for the guest fixture and the demo.

**Spec:** The [graphics design](../specs/2026-11-26-graphics-design.md) is normative for every value below, and [ADR 0013](../../adr/0013-graphics-device.md) explains why. Read both, then `spec/devices/mmio-v2.md`, `spec/devices/mmio-v3.md`, `spec/snapshots/format-v6.md`, `spec/abi/c-odin-v8.md`, `hardware/devices/` and `simulator/machine/`.

The [delivery graph and ledger](2026-11-26-graphics-delivery.md) track task dependencies, agent assignments
and independent review decisions.

## Global Constraints

- **Versions:** ABI **v9** (`CONS32_ABI_VERSION` 9, Odin `ABI_VERSION :: 9`), snapshot **v7** (header `43 33 32 53 07 00 00 00`, 29,512,840 bytes), peripherals **v4** and bus memory **v3**. `CONS32_DEVICE_BYTES` is 12,560,128 and the graphics block starts at device offset 10,821,120.
- **Do not touch** `hardware/cpu/`, `microcode/`, the native ISA or the sound files, except for the IRQ mask. Do not change any legacy offset, address, reset value or timing.
- **Windows:**
  - The video registers are at `F005C000–F005C0FF` in the 0-wait peripheral window. They are aligned full-word accesses served by `cons32_devices_bus`.
  - The graphics window `F0100000–F02FFFFF` takes one wait edge, so an access takes 3 edges. Its regions take byte lanes and are served by `cons32_video_bus`. Unclaimed addresses return ERROR.
- **Refusals:** tile and map RAM writes return ERROR while STATUS is busy (1). SUBMIT returns ERROR unless the state is idle (0) and the value is 1. Out-of-range register values and set reserved bits return ERROR and change nothing.
- **Clock:** the video accumulator adds 60 per device tick and completes a VB at 16,000,000. VBs fall on edges 266,667, 533,334 and 800,000 after reset, and 60 VBs on edge 16,000,000.
- **Render duration:** `D = 512 + ceil(B / 8) + ceil(S / 4)`. The maximum is 175,616. The submit edge's tick counts as the first edge.
- **Tick order:** timers, disk, sound, then video (busy countdown, then VB), then the IRQ levels. IRQ source 6 is VB, and `IRQ_MASK` is `7F`.
- **Arithmetic:** transforms use exact `int64_t` sums and one `floor_div(x, 2^17)`, implemented with an explicit helper (`video_floor_div17`), never an implementation-defined shift of a negative value. All modulo reductions of signed coordinates return non-negative results.
- **Budget:** 393,216 samples. Acceptance walks descriptors in index order, and the first enabled sprite that would exceed the budget drops itself and every later enabled sprite.
- **Composition:** use display copies, the front buffer and the front buffer's recorded scene size. The text plane is drawn only in raster 0.
- **Coding rules:** follow `docs/coding-standard.md`: 400 lines per file and 100 per function, warnings at 300 and 60, 120 columns. New C files go in `hardware/devices/` and are picked up by the `wildcard` in the Makefile.
- **Test values** are derived by hand from the design, never by running the code. Fixture helpers may build VRAM content but must not call the renderer to produce expected values.
- **Commits:** one per task on this worktree's branch, ending with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Nothing is pushed or merged without the owner.

## Review Focus

1. **Sprites far off-scene or with extreme pivots.** With X = −32768, PX = 32767 and a 64 × 64-tile source, the box arithmetic must not overflow `int32_t`, the cost must be 0 and nothing may be drawn. Pinned in Task 6 (`sprite_extreme_coordinates`).
2. **Extreme affine matrices.** With PA–PD = `80000000` on a sprite with a 2,048 × 2,048 box, the `int64_t` sums stay in range and every sample is transparent or a valid source pixel. The render must not crash or read outside VRAM. Pinned in Task 7 (`sprite_affine_extreme_matrix`).
3. **A submit in the wrong state.** A SUBMIT write while busy or ready, or a value other than 1, returns ERROR and leaves the state, counters and back buffer unchanged. Pinned in Task 3 (`submit_refused_when_not_idle`).
4. **A presentation rectangle that leaves the raster.** A negative origin, a clip larger than the raster and 2× scale at the right and bottom edges must not index outside the scene or the RGB buffer. Pinned in Task 9 (`compose_window_offscreen`).
5. **A snapshot taken mid-render.** A restore must publish on the same edge with the same bytes. A crafted snapshot with busy and remaining 0, or remaining above RENDER_EDGES, must be rejected. Pinned in Task 10 (`snapshot_busy_replay` and `video_valid_rejects_render_state`).

---

## File Structure

| File | Responsibility |
| --- | --- |
| `spec/bus/memory-v3.md`, `spec/devices/mmio-v4.md`, `spec/snapshots/format-v7.md`, `spec/abi/c-odin-v9.md` | Normative specifications, transcribed from the design |
| `hardware/include/cons32_devices.h` | Public layout constants, ABI v9 declarations |
| `hardware/devices/video_internal.h` | Video word indices, offsets, `Video_Box`, `Sprite_Plan`, internal prototypes |
| `hardware/devices/video_registers.c` | Register decode, write validation, `cons32_video_peek` |
| `hardware/devices/video_window.c` | `cons32_video_bus`: graphics window regions, wait edge, busy refusal |
| `hardware/devices/video_frame.c` | `video_reset`, `video_tick` (countdown, VB latch and publish, IRQ 6), `video_submit` |
| `hardware/devices/video_tile.c` | `video_tile_pixel`, `video_floor_div17`, `video_mod` |
| `hardware/devices/video_background.c` | Text and affine background sampling |
| `hardware/devices/video_sprite.c` | Sprite box, cost and sampling |
| `hardware/devices/video_render.c` | Sprite acceptance, duration, painter's order into the back buffer |
| `hardware/devices/video_compose.c` | `cons32_video_compose`: raster, keyed scene window |
| `hardware/devices/video_text.c` | Text plane and cursor composition, moved from `simulator/machine/text.odin` |
| `hardware/devices/video_valid.c` | `video_valid` for snapshot restore |
| `tests/components/video_test.h`, `video_*_test.c`, `video_main.c` | C fixtures, built as `build/video-tests` |
| `simulator/machine/clock.odin` | `clock_edge`, moved from `machine.odin`, with graphics routing |
| `simulator/machine/video.odin` | `frame_size`, `frame_rgb`, `video_peek`, `run_vblanks` |
| `simulator/machine/video_test.odin` | Wait edges, legacy frame, snapshot replay |
| `simulator/desktop/options.odin` | Desktop option parsing (`--once`, `--vblanks`, `--frame`) |
| `tools/videobench/main.odin` | Host wall-clock benchmark |
| `compiler/runtime/include/cons32.h` | Guest register and window macros and descriptor packing |
| `compiler/runtime/include/cons32_affine.h` | Opt-in affine box helper |
| `tests/integration/graphics/fixture.c` | Compiled guest fixture: priority, clip, budget and counters |
| `examples/graphics/{demo.h,desktop.c,scenery.c,emblem.c,trig.c}` | The end-to-end demo |
| `tests/integration/graphics.sh` | Monitor export, probes, replay and benchmark smoke run |

---

### Task 1: Specifications, versions and layout

Settle every version number before any behavior exists, while keeping legacy behavior identical.

**Files:**
- Create: `spec/bus/memory-v3.md`, `spec/devices/mmio-v4.md`, `spec/snapshots/format-v7.md`, `spec/abi/c-odin-v9.md`
- Create: `hardware/devices/video_internal.h`, `hardware/devices/video_frame.c` (reset only), `hardware/devices/video_valid.c` (register words only)
- Modify: `hardware/include/cons32.h` (ABI 9), `hardware/include/cons32_devices.h`, `hardware/devices/internal.h` (`IRQ_MASK` `7F`, `IRQ_VBLANK`), `hardware/devices/devices.c` (reset and valid call video), `simulator/bindings/cpu.odin`, `simulator/machine/snapshot.odin` (header `\x07`)
- Modify: `tests/components/test_devices.c:236-237` (expect `0x65`), `simulator/machine/snapshot_test.odin` and `sound_snapshot_test.odin` (sizes and offsets), `tests/integration/*.sh` (any snapshot size)
- Test: `tests/components/video_main.c`, `tests/components/video_layout_test.c`, Makefile target `build/video-tests` added to `test-devices`

**Interfaces:**
- Produces, in `cons32_devices.h`:
  - `CONS32_VIDEO_OFFSET` (10821120), `CONS32_VIDEO_WORDS` (64), `CONS32_HIRES_OFFSET`, `CONS32_TILE_OFFSET`, `CONS32_MAP_OFFSET`, `CONS32_SPRITE_OFFSET`, `CONS32_SCENE_PALETTE_OFFSET`, `CONS32_SCENE_OFFSET`, all at the design's payload offsets
  - `CONS32_HIRES_WIDTH` 1024, `CONS32_HIRES_HEIGHT` 768, `CONS32_SCENE_STRIDE` 640, `CONS32_SCENE_BYTES` 307200
  - `CONS32_GFX_BASE`, `CONS32_GFX_END`, `CONS32_VIDEO_BASE`, `CONS32_COMPOSE_MAX_BYTES`, `CONS32_SPRITE_BUDGET` 393216
- Produces, in `video_internal.h`:
  - `enum video_word`, using the design's word table: `VIDEO_RASTER` = 0 … `VIDEO_PRESENT_KEY` = 17, `VIDEO_DISPLAY_CONTROL` = 18 … `VIDEO_DISPLAY_KEY` = 22, `VIDEO_STATE` = 23, `VIDEO_REMAINING`, `VIDEO_ACCUMULATOR`, `VIDEO_FRAME`, `VIDEO_PUBLISHED`, `VIDEO_FRONT`, `VIDEO_SPRITE_RESULT`, `VIDEO_SPRITE_SAMPLES`, `VIDEO_RENDER_EDGES`, `VIDEO_BACK_SIZE`, `VIDEO_FRONT_SIZE` and `VIDEO_DROPPED` = 34
  - `uint32_t video_read(const uint8_t *state, enum video_word word)` and `void video_write(uint8_t *state, enum video_word word, uint32_t value)`
  - `void video_reset(uint8_t *state)` and `uint32_t video_valid(const uint8_t *state)`

- [ ] **Step 1: Write the four spec files.** Transcribe the design. Each names its predecessor (memory v2, mmio v3, format v6, c-odin v8) and lists only what changes. `mmio-v4.md` carries the register map, the tile, map and descriptor formats, the transform formulas, priority, the budget, timing and composition. `format-v7.md` carries the payload table, the video words and restore validation.
- [ ] **Step 2: Write the failing layout tests** in `video_layout_test.c`:
  - `layout_constants`: `CONS32_DEVICE_BYTES == 12560128`, `CONS32_SCENE_OFFSET + 2 * CONS32_SCENE_BYTES == CONS32_DEVICE_BYTES` and `cons32_cpu_abi_version() == 9`.
  - `video_reset_values`: after `cons32_devices_reset` on a zeroed array:
    - `video_read` SCENE_SIZE = `0x01E00280`, BG1_PA = BG1_PD = `0x00010000` and CLIP_SIZE = `0x03000400`;
    - display CLIP_SIZE = `0x03000400`, and the back and front sizes = `0x01E00280`;
    - scene palette entry 255 = `0x00FFFFFF` and entry 3 = `0x000000FF`, the RGB332 rule;
    - every other video word is 0.
  - `video_reset_clears_vram`: set a byte in each region, reset, and expect 0 everywhere except the palettes. The disk and sample RAM bytes survive.
  - `irq_enable_seven_bits`: an IRQ ENABLE write of `0xFFFFFFE5` reads back `0x65`.
- [ ] **Step 3: Run `make build/video-tests && build/video-tests`.** Expected: a compile failure on the missing constants.
- [ ] **Step 4: Implement the constants, `video_reset` and register-word `video_valid`.** For now, valid means reset-shaped ranges for words 0–34 and reserved words zero, and Task 10 completes it. `devices.c` calls `video_reset` from `cons32_devices_reset` and `video_valid` from `cons32_devices_valid`. Update the Odin bindings: `DEVICE_BYTES :: 12_560_128` as a formula, and `ABI_VERSION :: 9`.
- [ ] **Step 5: Run `make test`.** Expected: PASS. The legacy frame tests (`devices.sh` 921,615-byte PPM) and `text_test.odin` are unchanged.
- [ ] **Step 6: Commit** `video: ABI v9, snapshot v7 and the graphics device layout`.

### Task 2: Register decode and the graphics window

**Files:**
- Create: `hardware/devices/video_registers.c`, `hardware/devices/video_window.c`, `simulator/machine/clock.odin`
- Modify: `hardware/devices/bus.c` (route `F005C000–F005C0FF` to `video_register_access`), `simulator/machine/machine.odin` (remove `clock_edge`), `simulator/bindings/cpu.odin` (foreign `cons32_video_bus` and `cons32_video_peek`, constants)
- Test: `tests/components/video_bus_test.c`, `simulator/machine/video_test.odin`

**Interfaces:**
- Consumes: `video_read` and `video_write` (Task 1).
- Produces:
  - `uint64_t video_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)`
  - `uint64_t cons32_video_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data, uint32_t lanes, uint32_t waited)`, which returns 0 while `waited < 1` and the `cons32_memory_cycle` encodings otherwise
  - `uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value)`
  - `uint64_t video_submit(uint8_t *state)`, declared here as a stub that sets busy with D = 512, and finished in Task 3
- Test header `video_test.h`: `vwrite(state, address, value)` and `vread(state, address)`. Addresses below `CONS32_GFX_BASE` go through `cons32_devices_bus`, and others through `cons32_video_bus` with `waited = 1`. Also `vbyte(state, address, value)` for a single lane.

- [ ] **Step 1: Write the failing tests** in `video_bus_test.c`:
  - `register_write_rules`:
    - RASTER takes 1 and reads 1; writing 2 is ERROR and leaves 1;
    - SCENE_SIZE `0x01E00281` (width 641) is ERROR, and so are `0x01E10280` (height 481) and `0x00000000`;
    - BG0_CONTROL with bit 12 is ERROR, and BG1_CONTROL with bit 12 reads back;
    - a width code of 3 (`0x30`) is ERROR;
    - PRESENT_CONTROL `0x4` is ERROR, and PRESENT_KEY 256 is ERROR;
    - BG1_PA `0x80000000` reads back `0x80000000`;
    - a read of SUBMIT, a write of STATUS and offset `0x0C0` are each ERROR;
    - a byte-lane access to RASTER (lanes 1) is ERROR.
  - `window_regions`: `vbyte` at `F0100000`, `F01BFFFF`, `F0200000`, `F0240000`, `F0248000`, `F0250000` and `F0252000` lands at the matching device offsets. `F01C0000`, `F0252400` and `F02FFFFC` are ERROR. A read before the wait (`waited = 0`) returns 0, which is not READY.
  - `peek_no_side_effects`: peeking STATUS and FRAME returns 1 with their values. Peeking offset `0x004` (SUBMIT, write-only) returns 0, and the state bytes are unchanged (`memcmp`).
- [ ] **Step 2: Write the failing Odin test** `graphics_window_wait_edges` in `video_test.odin`. A native program (native builder, as in `native_builder_test.odin`) does `LIT 0xF0100000; LIT 7; STB`. The bus trace shows the store taking 3 edges from latch to retire, and byte 0 of the high-resolution framebuffer region is 7. The same store to `0xF0000000` takes 2 edges.
- [ ] **Step 3: Run `build/video-tests` and `make test-core`.** Expected: FAIL.
- [ ] **Step 4: Implement the decode, the window and `clock.odin`.** `clock_edge` checks `GFX_BASE <= address < GFX_END` before the peripheral range and passes `request.waited`.
- [ ] **Step 5: Run `make test`.** Expected: PASS. `machine.odin` is now below 300 lines.
- [ ] **Step 6: Commit** `video: register decode and the graphics memory window`.

### Task 3: Frame clock, submit and publish

**Files:**
- Modify: `hardware/devices/video_frame.c`, `hardware/devices/devices.c` (call `video_tick` after `sound_tick`)
- Test: `tests/components/video_frame_test.c`

**Interfaces:**
- Consumes: `video_submit` (stub, Task 2) and `irq_raise(state, IRQ_VBLANK)`.
- Produces:
  - `void video_tick(uint8_t *state)`
  - `uint32_t video_render_edges(uint32_t background_samples, uint32_t sprite_samples)`
  - the full `video_submit`, which calls `video_render(state)`. `video_render` is a stub here: it fills the back buffer with BACKDROP, computes B from the enabled BG controls and SCENE_SIZE, and reports S = 0. It is completed in Tasks 6 and 8.
- Test helper: `tick(state, n)`, which calls `cons32_devices_tick` n times.

- [ ] **Step 1: Write the failing tests:**
  - `vblank_edges`: after reset, FRAME is 0 after 266,666 ticks and 1 after 266,667, with IRQ PENDING bit 6 set. It is 2 after 533,334 ticks in total and 3 after 800,000. After 16,000,000 ticks in total it is exactly 60.
  - `render_edges_formula`:
    - `video_render_edges(0, 0) == 512`;
    - `(307200, 0) == 38912`, `(614400, 393216) == 175616`;
    - `(1, 1) == 514`, from the ceilings;
    - `(153600, 0) == 19712`.
  - `submit_busy_ready`: after 1,000 ticks, write SUBMIT with no layers enabled. The next tick is the submit edge, 1,001.
    - STATUS reads 1 and RENDER_EDGES 512 straight after the write.
    - After 511 ticks STATUS is still 1. After 512 it is 2, because the submit edge's tick is the first of 512.
    - The back buffer is all BACKDROP (set to 9 before the submit), and the front buffer is still 0.
  - `publish_at_vblank`: the render from `submit_busy_ready` publishes on the tick of edge 266,667. FRONT flips to 1 and PUBLISHED is 1. STATUS is 0 and FRAME is 1. The front size equals the back size recorded at submit.
  - `late_render_skips_vblank`:
    - Submit 100 ticks before VB 1 with BG0 enabled at 640 × 480, so D = 38,912.
    - At VB 1, PUBLISHED is 0 and FRAME is 1. At VB 2, PUBLISHED is 1.
  - `ready_on_vblank_edge`: after 266,155 ticks, write SUBMIT, so the submit edge is 266,156 and the render is ready on tick 266,667, the first VB. PUBLISHED becomes 1 on that same tick.
  - `submit_refused_when_not_idle`, from Review Focus 3:
    - a SUBMIT while busy is ERROR, and so is one while ready;
    - a SUBMIT of value 2 while idle is ERROR;
    - each leaves STATUS, RENDER_EDGES, PUBLISHED and the back buffer bytes unchanged.
  - `busy_refuses_tile_and_map_writes`:
    - while busy, `vbyte` writes to `F0200000` and `F0248000` are ERROR and leave the bytes unchanged;
    - writes to `F0250000`, `F0252000`, `F0100000` and BG0_SCROLL succeed;
    - reads of `F0200000` succeed;
    - when idle again, the tile write succeeds.
  - `vblank_latches_presentation`: write PRESENT_KEY 5 and scene palette entry 1 = `0x123456`. The display copies are unchanged until the next VB tick, then equal the working values. The render state does not matter.
- [ ] **Step 2: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 3: Implement `video_tick`, `video_submit` and `video_render_edges`.** The VB sequence is: latch the display copies and palette; if ready, swap the buffers, copy the back size to the front size, increment PUBLISHED and go idle; increment FRAME; raise IRQ 6.
- [ ] **Step 4: Run `make test`.** Expected: PASS. Confirm that the `sound_irq_test` and `test_devices` IRQ tests still pass with bit 6 present.
- [ ] **Step 5: Commit** `video: virtual vertical blank, submit, busy and publish`.

### Task 4: Tiles, text backgrounds and the scene palette

**Files:**
- Create: `hardware/devices/video_tile.c`, `hardware/devices/video_background.c`
- Test: `tests/components/video_background_test.c`

**Interfaces:**
- Produces:
  - `uint32_t video_tile_pixel(const uint8_t *state, uint32_t tile, uint32_t x, uint32_t y)`, the nibble 0–15, with the tile taken modulo 8192
  - `int64_t video_floor_div17(int64_t value)`
  - `uint32_t video_mod(int64_t value, uint32_t modulus)`
  - `uint32_t video_background_sample(const uint8_t *state, uint32_t layer, uint32_t dx, uint32_t dy)`, which returns the scene index or 0 for transparent. Opaque indices are always ≥ 1.
- Test helpers: `put_tile_pixel(state, tile, x, y, nibble)` and `put_map(state, layer, mx, my, entry)`, which write VRAM bytes directly by offset.

- [ ] **Step 1: Write the failing tests:**
  - `tile_nibble_order`: tile 5, byte `32 × 5 + 4 × 2 + 1` = `0xA3`. Pixel (2, 2) is 3 and pixel (3, 2) is 10. Tile 8197 reads tile 5.
  - `floor_div17_negative`: −1 → −1, −131072 → −1, −131073 → −2, 131071 → 0, 131072 → 1.
  - `text_scroll_wrap`:
    - BG0 has a 32 × 32 map and block 1. Map entry (0, 0) = `0x3002` (bank 3, tile 2, so tile 1026), and tile 1026 pixel (4, 0) has nibble 6.
    - With SCROLL_X = 260, scene pixel (0, 0) samples map pixel x = 4, so the sample is 16 × 3 + 6 = 54.
    - With SCROLL_X = 65535 and SCROLL_Y = 0, scene (1, 0) samples map x = 0.
  - `map_sizes`: with width code 1 (64 tiles), map entry (40, 0) is at byte offset 80, and scene x = 320 samples it. With height code 2, entry (0, 100) is at byte `2 × 100 × 64`.
  - `map_flips`: entry `0x0C01` (both flips) at (0, 0), and tile 1 pixel (7, 7) = 9. Scene (0, 0) samples nibble 9 with bank 0, giving 9.
  - `transparent_index_zero`: an empty tile gives 0 for every pixel in both layers.
  - `disabled_layer`: with control bit 0 clear, the result is 0 regardless of the map.
- [ ] **Step 2: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 3: Implement** the tile fetch, the helpers and the text sampling.
- [ ] **Step 4: Run `build/video-tests`.** Expected: PASS.
- [ ] **Step 5: Commit** `video: tiles, palette banks and scrolling backgrounds`.

### Task 5: The affine background

**Files:**
- Modify: `hardware/devices/video_background.c`
- Test: `tests/components/video_affine_bg_test.c`

**Interfaces:** This task extends `video_background_sample` for BG1 with bit 12 set. Other layers are unchanged.

- [ ] **Step 1: Write the failing tests.** Each fills a 32 × 32 BG1 map whose tiles encode their own coordinates. Map pixel (mx, my) has nibble `1 + (mx + 3 × my) mod 15` in bank 1, so the scene index is `16 + 1 + (mx + 3my) mod 15`. That gives `expected(mx, my)` by hand.
  - `affine_identity`: the reset matrix with REF = 0. Scene (17, 9) = `expected(17, 9)` = 16 + 1 + (44 mod 15) = 31.
  - `affine_rotate_90`:
    - PA = 0, PB = `0xFFFF0000`, PC = `0x00010000`, PD = 0 and REF_X = `0x00400000`. Scene (dx, dy) samples (63 − dy, dx).
    - Scene (5, 0) gives `expected(63, 5)`, and scene (0, 10) gives `expected(53, 0)`.
    - Without wrap, scene (0, 64) is 0. With bit 13, scene (0, 64) gives `expected(255, 0)`.
  - `affine_scale_half`: PA = PD = `0x00008000`. Scene (9, 4) samples map (4, 2), from floor(9.5 / 2) = 4 and floor(4.5 / 2) = 2.
  - `affine_negative_ref`: REF_X = `0xFFFF8000` (−0.5). Scene (0, 0) samples x = floor((−65536 + 65536) / 131072) = 0. Scene (0, 0) with REF_X = `0xFFFF0000` samples x = −1, which is transparent without wrap and map x = 255 with wrap.
- [ ] **Step 2: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 3: Implement** the affine sampling.
- [ ] **Step 4: Run `build/video-tests`.** Expected: PASS.
- [ ] **Step 5: Commit** `video: affine background`.

### Task 6: Plain sprites, priority and clipping

**Files:**
- Create: `hardware/devices/video_sprite.c`, `hardware/devices/video_render.c` (painter's order, budget stubbed as "accept all")
- Test: `tests/components/video_sprite_test.c`, `tests/components/video_priority_test.c`

**Interfaces:**
- Produces:
  - `typedef struct { int32_t left, top, right, bottom; } Video_Box;`, half-open
  - `uint32_t video_sprite_box(const uint8_t *descriptor, uint32_t scene_size, Video_Box *clipped)`, which returns the clipped cost
  - `uint32_t video_sprite_sample(const uint8_t *state, const uint8_t *descriptor, int32_t dx, int32_t dy)`, which returns the scene index or 0
  - `void video_render(uint8_t *state)`, writing the back buffer
- Test helper: `put_sprite(state, n, words[16])`.

- [ ] **Step 1: Write the failing tests** in `video_sprite_test.c`:
  - `sprite_plain_pivot`: a 2 × 2-tile sprite at tile base 40 in bank 2, pixel (sx, sy) nibble `1 + (sx + 3sy) mod 15`, with X = 100, Y = 50 and PX = PY = 8.
    - Scene (92, 42) shows source (0, 0) = 16 × 2 + 1 = 33. Scene (107, 57) shows source (15, 15).
    - Scene (91, 42) and (108, 50) show the backdrop.
  - `sprite_flips`: as above with the horizontal flip. Scene (92, 42) shows source (15, 0). With both flips it shows source (15, 15).
  - `sprite_viewport_clip`:
    - A 4 × 4-tile sprite (32 × 32) has its box at (−10, −20). The cost is 22 × 12 = 264. Scene (0, 0) shows source (10, 20).
    - At X − PX = 630 the cost is 10 × 32 = 320.
    - With SCENE_SIZE 320 × 240 and a box at (300, 230), the cost is 20 × 10 = 200.
  - `sprite_extreme_coordinates`, from Review Focus 1: X = `0x8000` (−32768), PX = `0x7FFF` and a 64 × 64-tile source. The cost is 0, no back-buffer byte changes, and there is no undefined behavior under `-fsanitize=undefined` if the toolchain supports it.
  - `sprite_disabled`: bit 0 clear means cost 0 and nothing drawn.
- [ ] **Step 2: Write the failing tests** in `video_priority_test.c`. The probe pixel (20, 20) is covered by:
  - BG0, priority 1, index 40;
  - BG1, priority 1, index 41;
  - sprite 5, priority 1, index 52;
  - sprite 9, priority 1, index 53;
  - sprite 2, priority 2, index 34.

  The tests:
  - `priority_sprite_index_tie`: the result is 52.
  - `priority_without_sprite_5`: the result is 53.
  - `priority_no_sprites_bg0_over_bg1`: with sprites 5 and 9 disabled, the result is 40. Sprite 2 is behind at priority 2.
  - `priority_bg1_front`: with BG1 at priority 0, the result is 41.
  - `priority_sprite_2_front`: with sprite 2 at priority 0, the result is 34.
  - `priority_transparent_falls_through`: sprite 5's pixel nibble 0 at the probe gives 53.
  - `backdrop_behind_all`: all disabled gives BACKDROP 77.
- [ ] **Step 3: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 4: Implement** the box, sampling and painter's `video_render`. `video_submit` now calls it, and B is counted as enabled backgrounds × W × H.
- [ ] **Step 5: Run `build/video-tests`.** Expected: PASS.
- [ ] **Step 6: Commit** `video: sprites, layer priority and viewport clipping`.

### Task 7: Affine sprites and 512 × 512 sources

**Files:**
- Modify: `hardware/devices/video_sprite.c`
- Test: `tests/components/video_rotate_test.c`

The fixture is a 2 × 2-tile sprite with the Task 6 pattern, X = 100, Y = 50, PX = PY = 8, the affine bit set and the box at (−12, −12) of size 24 × 24, so word 9 = `0x00170017`. `src(sx, sy)` means scene index `33 + (sx + 3sy) mod 15`.

- [ ] **Step 1: Write the failing tests:**
  - `sprite_affine_identity_matches_plain`: the identity matrix renders the same 16 × 16 pixels as the plain sprite. The cost is 576 (24 × 24), against 256 for the plain sprite.
  - `sprite_rotate_90`: PA = 0, PB = −65536, PC = 65536 and PD = 0. (ux, uy) shows `src(7 − uy, 8 + ux)`:
    - scene (100, 50) shows `src(7, 8)`;
    - scene (92, 42) shows `src(15, 0)`;
    - scene (107, 57) shows `src(0, 15)`.
  - `sprite_rotate_45`: PA = PD = 46341, PB = −46341 and PC = 46341.
    - (ux, uy) = (0, 0) shows `src(8, 8)`, (3, 0) shows `src(10, 10)` and (0, 3) shows `src(5, 10)`.
    - (−9, 0) shows `src(1, 2)`.
    - (−12, −12) gives sy < 0, so the backdrop.
  - `sprite_scale_2`: PA = PD = 32768. (5, −3) shows `src(10, 6)`.
  - `sprite_floor_not_truncate`: identity with PX = 0. (ux, uy) = (−1, 0) is the backdrop, because sx = −1.
  - `sprite_affine_flip`: the 90° matrix with the horizontal flip. Scene (100, 50) shows `src(8, 8)`, since 16 − 1 − 7 = 8.
  - `sprite_512_source`: a 64 × 64-tile sprite at tile base 4096, plain, with the box at (0, 0).
    - Scene (511, 479) shows source (511, 479), which is tile 4096 + 59 × 64 + 63.
    - The cost is 512 × 480 = 245,760.
    - Tile base 8000 wraps: tile (0, 3) is (8000 + 192) mod 8192 = 0.
  - `sprite_affine_extreme_matrix`, from Review Focus 2: PA–PD = `0x80000000` and the box at (−1024, −1024) of size 2,048. Each sample is 0 or a valid index, no read leaves the tile region, and the render completes.
- [ ] **Step 2: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 3: Implement** the affine box from words 8–9 and matrix sampling.
- [ ] **Step 4: Run `build/video-tests`.** Expected: PASS.
- [ ] **Step 5: Commit** `video: affine sprites up to 512 by 512`.

### Task 8: The sprite budget and render accounting

**Files:**
- Modify: `hardware/devices/video_render.c`
- Test: `tests/components/video_budget_test.c`

**Interfaces:**
- Produces:
  - `typedef struct { uint32_t accepted_count; uint32_t drawn, dropped, samples; uint8_t accepted[16]; } Sprite_Plan;`, with one bit per descriptor
  - `void video_plan_sprites(const uint8_t *state, uint32_t scene_size, Sprite_Plan *plan)`

  `video_render` uses the plan. `video_submit` stores SPRITE_RESULT (`drawn | dropped << 16`), SPRITE_SAMPLES, DROPPED and RENDER_EDGES.

- [ ] **Step 1: Write the failing tests.** They use affine identity sprites with explicit boxes inside a 640 × 480 viewport.
  - `budget_exact_fit`:
    - sprite 0 has a 640 × 480 box, cost 307,200;
    - sprite 1 has a 336 × 256 box, cost 86,016;
    - sprite 2 has an 8 × 8 box;
    - sprite 3 is disabled;
    - sprite 4 is enabled with its box fully off-scene.

    After submit: SPRITE_SAMPLES 393,216, SPRITE_RESULT = 2 | 2 << 16 and STATUS bit 2 set. Sprite 2's pixels are not drawn. RENDER_EDGES = 512 + 98,304.
  - `budget_one_over`: sprite 1's box is 337 × 256, cost 86,272. SPRITE_SAMPLES 307,200 and SPRITE_RESULT = 1 | 3 << 16.
  - `budget_clipped_sprite_drawn`: a zero-cost sprite before the limit counts as drawn (`drawn` includes it) and costs nothing.
  - `budget_dropped_flag_resets`: a following submit without overrun clears STATUS bit 2.
  - `render_edges_with_layers`: both BGs enabled and SCENE_SIZE 320 × 240, with no sprites. RENDER_EDGES is 19,712.
  - `budget_ignores_transparency`: a sprite whose tiles are all 0 still costs its full clipped box.
- [ ] **Step 2: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 3: Implement** `video_plan_sprites` and the accounting.
- [ ] **Step 4: Run `build/video-tests`.** Expected: PASS.
- [ ] **Step 5: Commit** `video: sprite sample budget`.

### Task 9: The single composition path

**Files:**
- Create: `hardware/devices/video_compose.c`, `hardware/devices/video_text.c`, `simulator/machine/video.odin`
- Modify: `simulator/machine/devices.odin` (remove `frame_rgb` and `draw_framebuffer`), `simulator/machine/text.odin` (remove `draw_text`, `draw_cell`, `draw_cursor`, `palette_rgb` and `put_pixel`), `simulator/monitor/devices.odin` (`export_frame` uses `frame_size`), `simulator/bindings/cpu.odin` (`cons32_video_compose`)
- Test: `tests/components/video_compose_test.c`; the existing `simulator/machine/text_test.odin` runs unchanged

**Interfaces:**
- Produces:
  - `uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity, uint32_t *width, uint32_t *height)`
  - Odin: `frame_size :: proc(machine: ^Machine) -> (width, height: int)` and `frame_rgb :: proc(machine: ^Machine, pixels: []byte) -> bool`, which fills `pixels[:3 * width * height]` and is false when the buffer is too small
  - `MAX_RGB_BYTES :: 3 * 1024 * 768`. `RGB_BYTES` stays the 640 × 480 size.

- [ ] **Step 1: Write the failing tests** in `video_compose_test.c`:
  - `compose_legacy_sizes`: after reset, the width and height are 640 × 480. With capacity `3 × 640 × 480 − 1` the result is 0 and nothing is written. Framebuffer index 3 at (1, 0) gives RGB (0, 0, 255).
  - `compose_hires`: RASTER 1 gives 1024 × 768. A high-resolution byte at (1023, 767) set to `0xE0` composes as (255, 0, 0). MODE 1 with RASTER 1 still shows the framebuffer, so text is hidden.
  - `compose_scene_key_clip_scale`:
    - RASTER 1, high-resolution framebuffer filled with 7, raster palette entry 7 = `0x000102` and scene palette entry 20 = `0x00AABBCC`.
    - Write index 20 directly into front-buffer rows 0–3, columns 0–3, and set the front size word to 4 × 4 (`0x00040004`).
    - Display copies set through a VB: PRESENT_CONTROL 3, origin (10, 20), clip origin (12, 20), clip size (4, 100), key 7.
    - Probes: (10, 20) shows the raster (0, 1, 2), outside the clip. (12, 20) and (15, 27) show (AA, BB, CC). (16, 20) shows the raster, outside the clip. (13, 28) shows the raster, below the 8-row scaled scene.
    - With framebuffer index 8 at (13, 21), that pixel shows the raster color of index 8: it is covered.
  - `compose_window_offscreen`, from Review Focus 4:
    - origin (−3, −1), scale 2, scene 640 × 480, clip origin (−100, −100), clip size `0xFFFFFFFF`.
    - The result is 1024 × 768 with no out-of-bounds access. Raster (0, 0) shows scene (1, 0), since (0 + 3) / 2 = 1 and (0 + 1) / 2 = 0.
    - The same in raster 0 at 640 × 480.
  - `compose_uses_front_size`: publish a 4 × 4 scene, then write SCENE_SIZE 640 × 480 without submitting. The composition still treats the scene as 4 × 4.
  - `compose_text_over_scene`: raster 0 with MODE 2. A glyph pixel draws over a scene pixel. In MODE 1 the scene is hidden.
- [ ] **Step 2: Run `build/video-tests`.** Expected: FAIL.
- [ ] **Step 3: Implement** `video_compose.c`, and move the text plane and cursor rules verbatim from `text.odin` into `video_text.c`. Replace the Odin drawing with calls to `cons32_video_compose`.
- [ ] **Step 4: Run `make test`.** Expected: PASS, and specifically:
  - `text_test.odin`, untouched, proves the legacy text and cursor pixels;
  - `devices.sh` checks the 921,615-byte PPM and its first bytes;
  - `console.sh` is unchanged.
- [ ] **Step 5: Commit** `video: one C composition path for raster, scene and text`.

### Task 10: Snapshot validation and replay

**Files:**
- Modify: `hardware/devices/video_valid.c`, `simulator/machine/video.odin` (`run_vblanks`), `simulator/monitor/options.odin` and `main.odin` (`--vblanks N` and the video summary line)
- Test: `tests/components/video_valid_test.c`, `simulator/machine/video_test.odin`

**Interfaces:**
- Produces:
  - `run_vblanks :: proc(machine: ^Machine, count: u32) -> (Run_Result, bool)`, which runs until FRAME has advanced `count` times, the machine halts or faults, or at most `count × 266_667 + 4096` edges pass
  - `video_peek :: proc(machine: ^Machine, offset: u32) -> (u32, bool)`
  - the monitor's `--vblanks N` (1–100,000), mutually exclusive with `--max-clocks`. It prints `Video: frames=%d published=%d render_edges=%d sprite_samples=%d dropped=%d`.

- [ ] **Step 1: Write the failing C tests:**
  - `video_valid_rejects_render_state`: starting from a valid reset state, set one word at a time, check `cons32_devices_valid == 0` and restore it. The cases:
    - state 3;
    - busy with remaining 0;
    - idle with remaining 5;
    - busy with remaining above RENDER_EDGES;
    - RENDER_EDGES 200,000;
    - RENDER_EDGES 100, which is nonzero but below 512;
    - accumulator 16,000,000;
    - front 2;
    - drawn 100 with dropped 29;
    - SPRITE_SAMPLES 393,217;
    - an invalid back size `0`;
    - display KEY 256;
    - BG0 control with bit 12;
    - reserved word 40 = 1;
    - dropped flag 2.
  - `video_valid_accepts_any_vram`: random bytes (seeded LCG) in every VRAM region, framebuffer and scene buffer keep the state valid.
- [ ] **Step 2: Write the failing Odin test** `snapshot_busy_replay`:
  - A looping native program (`L: BR L`) and host-side `cons32_devices_bus` writes set up BG0 and one rotated sprite. SUBMIT is written on clock 1,000.
  - Run 300 more clocks, which is mid-busy, and `save_snapshot`.
  - Machine A runs to 2 VBs and composes. Machine B restores, runs the same clocks and composes.
  - The PUBLISHED edge (the first clock at which `video_peek(0x00C) == 1`), the RGB bytes and the full device arrays are equal.
- [ ] **Step 3: Run `build/video-tests` and `make test-core`.** Expected: FAIL.
- [ ] **Step 4: Implement** the full `video_valid` (design "Restore validation", plus remaining = 0 when not busy), `run_vblanks` and the monitor options.
- [ ] **Step 5: Run `make test`.** Expected: PASS.
- [ ] **Step 6: Commit** `video: snapshot v7 validation and vblank-driven runs`.

### Task 11: The guest platform header and compiled fixture

**Files:**
- Modify: `compiler/runtime/include/cons32.h`
- Create: `compiler/runtime/include/cons32_affine.h`
- Create: `tests/integration/graphics/fixture.c`, `tests/integration/graphics.sh` (fixture part)
- Modify: `Makefile` (`build/graphics-fixture.c32n`, `test-graphics` added to `test`)

**Interfaces:**
- Produces the following macros in `cons32.h`, and Tasks 12 and 13 use them:
  - `CONS32_VIDEO_STATUS`, `_SUBMIT`, `_FRAME`, `_PUBLISHED`, `_RASTER`, `_SCENE_SIZE`, `_BACKDROP`, `_SPRITE_RESULT`, `_SPRITE_SAMPLES`, `_RENDER_EDGES`, `CONS32_BG_CONTROL(n)`, `CONS32_BG_SCROLL(n)`, `CONS32_BG1_MATRIX` (4 words), `CONS32_BG1_REF_X`, `_Y` and `CONS32_PRESENT_CONTROL`, `_ORIGIN`, `_CLIP_ORIGIN`, `_CLIP_SIZE`, `_KEY`, all `volatile uint32_t *`
  - `CONS32_HIRES_FRAMEBUFFER`, `CONS32_TILE_RAM`, `CONS32_MAP(n)` and `CONS32_SCENE_PALETTE`, plus `CONS32_SPRITE(n)` (`volatile uint32_t *` to 16 words)
  - `CONS32_IRQ_VBLANK (1u << 6)`
  - the packers `CONS32_PACK_XY(x, y)`, `CONS32_SPRITE_SIZE(base, w, h)`, `CONS32_SPRITE_CTRL(enable, affine, hflip, vflip, priority, bank)`, `CONS32_BOX_SIZE(w, h)` and `CONS32_BG_CTRL(enable, priority, wcode, hcode, block, affine, wrap)`
- `cons32_affine.h` provides `void cons32_sprite_affine_box(const int32_t m[4], uint32_t w_px, uint32_t h_px, int32_t px, int32_t py, uint32_t words[2])` as a `static inline` function. Include it in the translation units that call the helper.
- About the box helper: it maps the four source corners relative to the pivot through the inverse of the matrix. It uses the adjugate, divides once by the determinant with integer division, and pads by 2 pixels. That needs no floating point and no 64-bit types. Because the compiler has no `long long`, it splits the multiplications into 16-bit halves. A zero determinant returns a 1 × 1 box.

- [ ] **Step 1: Write the fixture program** `fixture.c`, using `cons32_affine.h` for the helper and platform macros.
  - Set MODE 0, because runtime startup selects text mode 1, which would hide the scene. Keep raster 0, BACKDROP 0, PRESENT_CONTROL 1 and key 0, with the default origin and clip. Both backgrounds stay disabled.
  - Tile 1 has every nibble 4, and tile 2 every nibble 5.
  - Sprite 0: affine identity, X = Y = 0, PX = PY = 0, a 1 × 1-tile source at tile 1, bank 3, box (0, 0) of 640 × 480. Its cost is 307,200.
  - Sprite 1: the same with tile 2 at X = Y = 2 and a box (0, 0) of 336 × 256. Its cost is 86,016.
  - Sprite 2: plain, 1 × 1 tile at (0, 0). Its cost is 64, so it is dropped.
  - Submit, then spin until PUBLISHED = 1. Halt with TOS = `(SPRITE_SAMPLES == 393216) | (SPRITE_RESULT == 0x00010002) << 1 | (RENDER_EDGES == 98816) << 2 | (STATUS == 4) << 3`. The device is idle and retains the dropped-sprite flag. A pass is TOS `0000000F`.
- [ ] **Step 2: Add to `graphics.sh`:**
  - Compile with `build/cons32cc` and run `build/cons32-monitor --native build/graphics-fixture.c32n --max-clocks 20000000 --frame "$scratch/fixture.ppm"`. Expect `Halted`, `TOS=0000000F` and a 921,615-byte PPM.
  - Probe at PPM offset `15 + 3 × (640y + x)`. Scene palette entries keep their RGB332 boot colors.

    | Pixel | Expected | Why |
    | --- | --- | --- |
    | (4, 4) | `24b600` | Index 52: sprite 0 is in front of sprite 1 at equal priority |
    | (9, 9) | `24b655` | Index 53: sprite 1 only |
    | (20, 20) | `000000` | The backdrop |
- [ ] **Step 3: Run `make test-graphics`.** Expected: FAIL before the header exists and PASS after.
- [ ] **Step 4: Run `make compiler-selfcheck`.** Expected: PASS. The compiler sources do not include `cons32.h`.
- [ ] **Step 5: Commit** `runtime: graphics registers and sprite helpers in cons32.h`.

### Task 12: The desktop and the benchmark

**Files:**
- Create: `simulator/desktop/options.odin`, `tools/videobench/main.odin`
- Modify: `simulator/desktop/main.odin` (texture per raster size, `--vblanks`, `--frame`), `simulator/desktop/input.odin:55` (clamp the pointer to `frame_size`), `Makefile` (`build/cons32-videobench`, `bench-video`)

**Interfaces:**
- The desktop usage becomes `cons32-desktop [--once] [--vblanks N] [--frame FILE] PROGRAM.c32n`. With `--vblanks N` the run stops after N VBs instead of at a halt. It requires `--once`. With `--frame`, the desktop writes the bytes it last passed to `SDL_UpdateTexture` as a binary PPM using the monitor's header format.
- `cons32-videobench [--iterations N]` builds the worst-case scene host-side:
  - 640 × 480, both backgrounds with BG1 affine at 30°;
  - sprites totalling 393,216 samples, with an affine 512 × 512 source;
  - raster 1 with a full-scene window at 2× clipped.

  It prints `render_edges=175616 render_ns=… compose_ns=…`, the median over N iterations, default 60.

- [ ] **Step 1: Write the desktop changes.**
  - Create the texture at `frame_size`, and call `RenderSetLogicalSize` and recreate the texture when the size changes between presents.
  - Allocate `MAX_RGB_BYTES` once.
- [ ] **Step 2: Write `videobench`.** It uses `machine` and the bindings, so it can only run host-side writes.
- [ ] **Step 3: Run the checks.**
  - `make desktop build/cons32-videobench`.
  - `build/cons32-videobench --iterations 1` prints `render_edges=175616`.
  - `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy build/cons32-desktop --once build/devices-demo.c32n` still prints `Presented 640 x 480 framebuffer…`.
- [ ] **Step 4: Commit** `desktop: raster-sized presentation, vblank runs and frame dumps; add videobench`.

### Task 13: The end-to-end demo

**Files:**
- Create: `examples/graphics/demo.h`, `desktop.c` (main, desktop drawing, frame loop), `scenery.c` (procedural sky, hills and cloud tiles and maps), `emblem.c` (a procedural 256 × 256 compass-rose sprite, 32 × 32 tiles, with a solid hub 16 pixels across), `trig.c` (a 65-entry 16.16 quarter-sine table and a rotation and scale matrix builder)
- Modify: `Makefile` (`build/graphics-demo.c32n`, `demo-graphics`, `export-graphics`, `test-desktop`), `tests/integration/graphics.sh`

**Demo layout.** The test relies on these invariants:

| Element | Specification |
| --- | --- |
| Raster | 1, desktop background raster index `0x49` |
| Game window frame | Index `0x6D`, `[96, 752) × [88, 600)` |
| Client area | Painted with key index `0xFE`, `[104, 744) × [112, 592)` |
| Presentation | Origin (104, 112), scale 2, clip = the client area, key `0xFE` |
| Scene | 320 × 240 |
| Foreground panel | Index `0x92`, drawn after the window, `[600, 960) × [400, 700)` |
| BG1 (priority 3) | Sky in horizontal bands, constant along x. Scene rows 0–15 use scene palette entry 17 = `0x3060C0` |
| BG0 (priority 2) | Hills and clouds, scrolling 1 pixel per frame from scene row 96 down. Rows 0–95 are transparent |
| Sprite 0 (priority 1) | The emblem, pivot (128, 128) at scene (160, 120). Angle = FRAME × 3 (of 256), scale from 0.5 to 0.75 by a triangle wave |
| Hub | Scene palette entry 33 = `0xF0D040` |

The frame loop waits for STATUS idle, writes the scroll, the matrix and the box, submits, then waits for FRAME to change. All animation derives from FRAME, so the run is deterministic.

- [ ] **Step 1: Write the demo.** Keep each file under 300 lines. Use `cons32.h` for device access and include `cons32_affine.h` where the demo computes the affine box.
- [ ] **Step 2: Measure the setup time.** Run `build/cons32-monitor --native build/graphics-demo.c32n --vblanks 600` and record the frame at which PUBLISHED first becomes nonzero, as F0. Choose N = F0 + 60, rounded up to a multiple of 30. Write N into the Makefile as `GRAPHICS_VBLANKS` and record it in the README.
- [ ] **Step 3: Add the integration checks** to `graphics.sh`:
  - `build/cons32-monitor --native build/graphics-demo.c32n --vblanks $N --frame "$scratch/demo.ppm"` gives a 2,359,312-byte PPM with header `P6\n1024 768\n255\n`, and the summary has `published=` at least 60 and `dropped=0`.
  - The probes are read with the existing `hex_bytes` helper. Index `0x49` is (2 × 255 / 7, 2 × 255 / 7, 1 × 255 / 3) = (72, 72, 85), index `0x92` is (145, 145, 170) and index `0x6D` is (109, 109, 85).

    | Pixel | Expected | Why |
    | --- | --- | --- |
    | (20, 20) | `484855` | Desktop index `0x49` |
    | (700, 500) | `9191aa` | The panel covers the game |
    | (108, 116) | `3060c0` | Sky band, scene (2, 2) |
    | (424, 352) | `f0d040` | The hub at scene (160, 120) |
    | (100, 100) | `6d6d55` | The window frame |
  - Replay: `--vblanks 60 --save "$scratch/mid.c32s"`, then `--restore "$scratch/mid.c32s" --vblanks $((N - 60)) --frame "$scratch/replay.ppm"`, then `cmp "$scratch/demo.ppm" "$scratch/replay.ppm"`.
  - `build/cons32-videobench --iterations 1` exits with 0.
- [ ] **Step 4: Extend `test-desktop`.** After the existing command, run `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy build/cons32-desktop --once --vblanks $N --frame build/desktop-graphics.ppm build/graphics-demo.c32n`, then `cmp build/desktop-graphics.ppm build/graphics-export.ppm`. `test-desktop` depends on `build/graphics-export.ppm`, which the `export-graphics` recipe writes. That proves SDL and the export share the composed bytes.
- [ ] **Step 5: Add the Make targets.** `demo-graphics` runs `build/cons32-desktop build/graphics-demo.c32n`. `export-graphics` runs `build/cons32-monitor --native build/graphics-demo.c32n --vblanks $(GRAPHICS_VBLANKS) --frame build/graphics-export.ppm`.
- [ ] **Step 6: Run `make test` and `make test-desktop`.** Expected: PASS.
- [ ] **Step 7: Commit** `examples: 1024x768 desktop with a keyed, rotating game window`.

### Task 14: Documentation, provenance and measurements

**Files:**
- Modify: `README.md` (a graphics section with the demo commands, the status table and spec links), `docs/fpga-and-verification.md` (a graphics section from the design's FPGA mapping, plus differential step 7 additions: scene buffer, publish edge, IRQ 6), `docs/adr/0008-personal-computer-devices.md` (amendment line), `docs/adr/0013-graphics-device.md` (status Accepted, once the owner approves), `docs/provenance/sources.md`
- Add these provenance rows:
  - The Game Boy Advance is a reference for tiles, palette banks, affine backgrounds and sprites, and for the PA–PD names. CONS-32 defines its own register layout and encodings.
  - The demo artwork is original and generated procedurally in `examples/graphics`.

- [ ] **Step 1: Run `make bench-video` three times.** Record the median `render_ns` and `compose_ns`, with the machine, toolchain and date, in the design's "Open measurements" section. Do not assert them in tests.
- [ ] **Step 2: Update the documents above.** The README demo commands are `make demo-graphics` and `make export-graphics`. Name the PPM path.
- [ ] **Step 3: Run `make test` and `make test-desktop`.** Expected: PASS. `make check` reports no new warnings.
- [ ] **Step 4: Commit** `docs: graphics device, measurements and provenance`.

---

## Acceptance Summary

| Requirement | Proven by |
| --- | --- |
| Legacy compatibility | Task 1 and Task 9: `make test` with the unchanged `text_test.odin`, `devices.sh` 921,615-byte PPM and `console.sh` |
| Both resolutions | Task 9 `compose_legacy_sizes` and `compose_hires`; Task 13 1024 × 768 export |
| Tile scrolling | Task 4 `text_scroll_wrap` and `map_sizes`; Task 13 moving BG0 |
| Sprite transforms | Task 7 rotation, scale, flip and 512 × 512 fixtures |
| Palette independence | Task 3 `vblank_latches_presentation`; Task 9 scene and raster palettes in one frame |
| Clipping and occlusion | Task 6 `sprite_viewport_clip`; Task 9 key, clip and offscreen tests; Task 13 panel probe |
| Exact budget boundaries | Task 8 `budget_exact_fit` and `budget_one_over` |
| Snapshot replay | Task 10 `snapshot_busy_replay`; Task 13 monitor replay `cmp` |
| Shared SDL and headless path | Task 13 `test-desktop` `cmp` |
| Independent timing measurement | RENDER_EDGES, FRAME and PUBLISHED (Tasks 3 and 8); `cons32-videobench` (Tasks 12 and 14) |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
