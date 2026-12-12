<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the Graphics V2 device in the C17 model beside the V1 device, selected per machine,
then carry it through snapshots, the hosts, libgfx and the kernel until it can replace V1.

**Architecture:** The canonical device array keeps part 1 (every device outside graphics) at its
V1 offsets. Part 2 has a V1 or V2 layout, chosen by general register word 25. Display-side code
(palettes, Coppers, glyphs, regions, sequencer device words, composition) reaches its memories
through a per-selection layout table, so one implementation serves both devices. The V2 engines
(commit, frame model, command processor, upload window, pixel processors) live in new
`hardware/devices/gfx2_*` files. The model executes a frame atomically at its start.

**Tech Stack:** C17 reference model, Odin hosts, HolyC32/C guest libraries, make.

**Spec:** [ADR 0038](../../adr/0038-graphics-v2-contract.md),
[peripherals v14](../../../spec/devices/mmio-v14.md) and its
[upload companion](../../../spec/devices/mmio-v14-upload.md),
[bus memory v9](../../../spec/bus/memory-v9.md),
[command-list ISA v1](../../../spec/graphics/command-list-v1.md),
[pixel-processor ISA v1](../../../spec/graphics/pixel-processor-v1.md),
[snapshot format v19](../../../spec/snapshots/format-v19.md),
[C/Odin ABI v22](../../../spec/abi/c-odin-v22.md),
[libgfx v3](../../../spec/abi/libgfx-v3.md) and its
[frames companion](../../../spec/abi/libgfx-v3-frames.md).

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- `CONS32_DEVICE_V2_BASE_BYTES` is 36,170,624; A, the video-word offset, is 35,986,944.
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Maximum sizes: 1 MiB, 256 KiB, 256 KiB, 256 MiB. Each is a power of two.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite).

## Review Focus

1. A V2 array must never be touched through a V1 offset constant. Every display-side entry point on a V2 machine must stay inside its array (test: compose, tick and bus on a minimum-size V2 array under ASan).
2. A COMMIT on a vertical-blank edge must not be activated on that edge (test in Task 3).
3. A frame whose completion edge is a vertical-blank edge is published on that edge (test in Task 3).
4. GRAPHICS_RELEASE during a copy window discards the commit without a result (test in Task 3).
5. IRQ mask width: a V1 machine keeps `1FF`, a V2 machine takes `3FF` (test in Task 2).

## Open design issues

- **Framebuffer read-back inside bands (owner, 2026-12-11, under discussion).** The pixel
  processors never read VRAM; `DST` reads only the band's output buffer. Blending with existing
  framebuffer content needs a `LOAD` into TRAM first, but transfer descriptors are static, so a
  `LOAD` in a `BANDS` body copies the same rectangle every band. Today's workaround is one `BANDS`
  per hand-split strip. A candidate fix is a band-relative `LOAD` (or a band flag on transfer
  descriptors) whose Y advances by `b × h`. Not decided; implementation continues on v1 as
  specified.

- **PP dispatch model (owner, 2026-12-11, under discussion).** The owner pictured the CP feeding
  programs to pixel processors as each finishes, so PPs chain and run independently. v1 has one
  4-lane SIMD array that runs `DRAW`s in list order, with overlap allowed only by the scoreboard
  and no cost credit for it (ruling C6). Several PPs running different draws at once is compatible
  with sequential equivalence, but it would need the cost model and the scoreboard rules revisited.
  *Owner, 2026-12-11:* the PP is in effect a small pixel shader, so SIMD is fine for now; try
  other configurations once the simulator gives numbers.
- **A row-synchronous VRAM engine (owner, 2026-12-11, under discussion).** The owner sees value in
  keeping a scene-Copper-like unit that works on target buffers in VRAM, built for the pool's
  bursts (a Copper/PP hybrid), so raster effects on VRAM need no small-chunk copy-back. It is
  related to the band read-back issue above: a band-relative streaming `LOAD`/`STORE` plus
  `ROWTAB` covers part of it.
  *Owner, 2026-12-11:* leaning towards a Copper that sits at the VRAM end on the final render
  target, without PP functionality. To settle: how it differs from the kept Display Copper, which
  already applies per-row effects to the final picture at composition without changing pixels.
- **(d) A V2-native retained command-list API (owner follow-up, 2026-12-11, not scheduled).** The
  program keeps a list of raster commands, for example a linked list, and submits it again each
  frame. Typed text is one text command whose glyph count grows, and each frame rasters it whole
  or not at all, which is consistent with LIBGFX ruling G16. It is likely a builder library over
  list mode (Stage 7 Task 12) or over the batch. It needs a brainstorm and an ADR, after Stage 7.
- **(e) The decoded-command cap refuses scenes that V1 draws (Stage 7 Task 8 review, 2026-12-11;
  the owner accepted it as a `CONS32_DEVICE_NO_SPACE` case the same day; a remedy is not
  scheduled).** A band body is decoded once for every band, and LIBGFX keeps each part of the
  working set within 2,048 of the 4,096 decoded commands. A 640 × 480 scene on 32,768 bytes of
  output TRAM has ten bands, so 128 sprites that go from plain to affine or back about 62 times
  or more in painter's order pass the cap, and `gfx_scene_submit` returns
  `CONS32_DEVICE_NO_SPACE` (LIBGFX v3, item 9 of "What callers observe"). The streamed plan only
  adds commands. Options: one sprite program for both kinds, since `DRAWD` gives a plain sprite
  the identity matrix, at the affine fetch charge; or a larger share of the command cap for the
  scene part when no owner batch shares the frame. Both need an equivalence and a cost study.
- **(f) Sequencer and DMA redesign: generic channels, event lines, validation at bind time.**
  (Owner, 2026-12-12; after V2 and before RTL work.) The sequencer contract (mmio-v12) specifies device
  policy as architecture: WAIT modes compare 32-bit counters (clocks, samples, frames, sound
  phase); the PCM STREAM fixes FIFO priority classes (64/128), priming, sealed clips and one read
  in flight; descriptors are revalidated per beat; the graphics stage protocol and Blitter queue
  guard live in the sequencer. The owner's RTL `cons32_single_sequencer` costs over 1,500 ALMs
  where a Copper plus DMA needs about 140–300. Direction: a lean list core (MOVE, WAIT, COPY,
  LOOP/JUMP, END); one generic DMA channel (source, wrap mask, count, pace, request/acknowledge)
  serving PCM rings, uploads and stage copies; WAIT selecting one of N device-owned event lines;
  three generic signals per channel (watermark crossed, done/drained, fault with reason);
  guarantees stated as deadlines (a producer N words ahead never starves) with FIFO depth and
  arbitration pinned per machine configuration for exact replay; range validation once at bind,
  per-beat checks reduced to a device lock line. V2 already retires the sequencer's graphics
  endpoints (mmio-v14), so an RTL V2 build can drop the stage and queue ports. Needs a brainstorm
  and an ADR.
- **(g) The RTL address path: decode on 32 bits, then narrow per block.**
  (Owner, 2026-12-12; an RTL requirement, before RTL work.) The owner's RTL carries a 24-bit
  physical address (`RAM_BITS = 24`). Bus memory v9 is a sparse 32-bit map: RAM at `00000000` to
  `RAM_SIZE − 1`, devices and the graphics block-RAM window at `F0000000–F02FFFFF`, ROM at
  `FFFE0000–FFFFFFFF`, everything else ERROR. Truncating to 24 bits before decoding aliases the
  device registers (`F004B000` becomes RAM `04B000`) and the ROM onto RAM, and caps the CPU pool at
  16 MiB, below MiSTer's SDRAM and any larger V2 configuration. Direction: decode the 32-bit CPU
  address first, with three cheap top-bit selects (RAM: below `RAM_SIZE`; I/O: top nibble `F` and
  bits 27:22 zero; ROM: top 15 bits set; otherwise ERROR), then pass each block only its own width
  (RAM `log2(RAM_SIZE)`, I/O 22 bits, ROM 17 bits). An internal physical bus, if wanted, is
  `RAM_BITS + 1` wide with the extra bit selecting I/O or ROM. The sequencer keeps its 28-bit
  device-address arguments (high nibble `F` supplied, mmio-v12) separate from a `RAM_BITS` RAM
  pointer instead of sharing one 24-bit path. Related to (f).

---

## Stages

| Stage | Delivers | Specs |
| --- | --- | --- |
| **1. Device core** (this plan, detailed below) | Configuration, the layout split, the V2 register page, working banks, COMMIT and the copy window, validation of flow commands and the frame descriptor, the frame model, publication, composition from VRAM, the CPU bus contract and SYSTEM_FEATURES bit 3 | mmio v14, ABI v22 §Creating, command-list §Flow/§Frame descriptor/§Validation/§Frame cost |
| 2. Upload window and bus v9 timing | FIFO, drain, refusals, reference masks, DEFERRED, the refresh rule and REFRESH_AGE, the retired certified retry | mmio v14 upload, memory v9 |
| 3. Command processor: state and transfers | `SURF`, `UNI`, `FENCE`, surfaces and display roles, `LOAD`, `STORE`, `MOVE`, `COPY`, `KEY`, `FILL`, `EXPAND`, `LINE`, the V1 Blitter arithmetic on VRAM and TRAM | command-list §State/§Transfers/§Bounds |
| 4. Pixel processors and bands | `PROG`, `BANDS`/`ENDB`, `DRAW`/`DRAWD`, `ROWTAB`, `RTAB`, `UNIL`, the fetch and ALU slots, fetch charges, V1 equivalence tests | pixel-processor v1, command-list §Dispatch/§Band replay |
| 5. Snapshots and ABI | Format v19, CPU block v8, ABI v22 inspection and version check, `CONS32_ABI_VERSION` 22 | format v19, ABI v22 |
| 6. Hosts | Odin bindings, the emulator, desktop and headless selection options, the debug path counters | ABI v22 |
| 7. libgfx driver layer | The V1 and V2 drivers, the identity rule, `make test` running the libgfx suites on both devices | libgfx v3, frames |
| 8. Kernel and callers | Moving direct graphics accesses behind libgfx, screen save and lend by VRAM copies, the kernel V2 spec gaps | ADR 0038 §7, Kernel |

Each later stage gets its own detailed plan when it starts.

---

## Stage 1: device core

### Task 1: Configuration and the layout split

**Files:**
- Modify: `hardware/include/cons32_devices.h` (selection constants, V2 offsets, configuration API)
- Create: `hardware/devices/graphics_layout.c`, `hardware/devices/graphics_layout.h`
- Modify: every display-side user of a part-2 offset constant: `video_compose.c`, `video_window.c`, `video_stage.c`, `video_frame.c`, `video_copper.c`, `video_glyph.c`, `video_regions.c`, `video_extension_internal.h`, `sound_pcm.h`, `hardware/memory/machine_seq.c`
- Modify: `hardware/devices/devices.c` (`cons32_devices_valid` accepts words 25–29 as a configuration)
- Test: `tests/components/video_layout_test.c` (extend), `tests/components/gfx2_config_test.c` (new)

**Interfaces:**
- Produces: `CONS32_GRAPHICS_V1` 1, `CONS32_GRAPHICS_V2` 2; `uint32_t cons32_devices_bytes(uint32_t graphics, uint32_t tram_input, uint32_t tram_map, uint32_t tram_output, uint32_t vram)`; `uint32_t cons32_devices_configure(uint8_t *state, uint32_t capacity, uint32_t graphics, uint32_t tram_input, uint32_t tram_map, uint32_t tram_output, uint32_t vram)`; `uint32_t cons32_devices_config(const uint8_t *state, uint32_t *words)`.
- Produces (internal): `typedef struct { uint32_t extension, scene_palette, copper_palette, copper_bank, glyph_map, glyph_ram, region, seq_device; } GraphicsLayout;` `const GraphicsLayout *graphics_layout(const uint8_t *state);` `bool graphics_is_v2(const uint8_t *state);` and V2-only `uint32_t gfx2_offset_tram_input/map/output(state, buffer)/vram(state)`.
- V2 part-2 offsets from A: extension +256, scene palette +384, Copper palette +2,432, Copper banks +3,456, glyph map +36,224, glyph RAM +85,376, regions +118,144, sequencer device words +118,656, Graphics V2 words +121,216, bank sets +122,240, input TRAM +183,680.

- [ ] Test `config_sizes`: `cons32_devices_bytes(1,0,0,0,0) == 40294272`; `(2,65536,16384,32768,16777216) == 53095296`; `(2,1<<20,1<<18,1<<18,1<<28) == 306441088`; `(1,65536,...) == 0`; `(2,65536*3,...) == 0`; `(2,32768,...) == 0`; `(3,0,0,0,0) == 0`.
- [ ] Test `config_roundtrip`: configure into zeroed minimum-size storage, `cons32_devices_reset`, `cons32_devices_config` returns `{2,65536,16384,32768,16777216}`, and reset preserves it. A capacity one byte short writes nothing and returns 0.
- [ ] Test `layout_v2_offsets`: `graphics_layout` on a V2 array returns A + the offsets above; on a zero array it returns the V1 constants.
- [ ] Implement the constants, the API and the layout table; replace each part-2 offset constant in the listed files with the layout field.
- [ ] `PATH="/usr/bin:$PATH" make test` passes with no V1 change; commit.

### Task 2: V2 reset, validity, bus routing and the register page

**Files:**
- Create: `hardware/devices/gfx2_internal.h` (Graphics V2 word indices from format v19, register offsets), `gfx2_reset.c`, `gfx2_registers.c`, `gfx2_window.c`
- Modify: `devices.c` (reset and valid dispatch by selection), `bus.c` (on V2: legacy framebuffer and retired V1 register offsets return ERROR; page `F005C300–F005C3FF` routes to `gfx2_register_access`), `video_window.c` (on V2: route to `gfx2_window_access`), `irq.c` (mask `3FF` on V2)
- Test: `tests/components/gfx2_bus_test.c`

**Interfaces:**
- Produces: `void gfx2_reset(uint8_t *state)`; `bool gfx2_valid(const uint8_t *state)`; `uint64_t gfx2_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data, uint32_t lanes)`; `uint64_t gfx2_window_access(uint8_t *state, uint32_t command, uint32_t address, uint32_t data, uint32_t lanes, uint32_t waited)`; `uint32_t gfx2_word(const uint8_t *state, uint32_t word)`, `void gfx2_word_write(uint8_t *state, uint32_t word, uint32_t value)`; `uint8_t *gfx2_set(uint8_t *state, enum gfx2_role role)` with roles WORKING, PENDING, ACTIVE.

- [ ] Tests: GFX_VERSION reads 2; GFX_CONTROL resets to 1; the four size registers read the configuration; a write to GFX_VERSION is refused Direction under v5.1 and ERROR under legacy; a partial lane mask is refused Width; GFX_CONTROL write of 4 is refused Value; a read of `F0000000`, `F0100000`, `F0200000`, `F0250000`, `F0265000`, `F02C0000` returns ERROR; offsets `000`, `0C0`, `0A4` return ERROR; the working list bank at `F0264000` and descriptor bank at `F0260000` read back byte-lane writes with one wait edge; IRQ_ENABLE accepts `3FF` on V2 and refuses bit 9 on V1; reset display bindings are `0`, `C0000`, `180000`, `1CB000` with scene size 640 × 480.
- [ ] Implement; the scene palette, Copper banks, glyph memories keep their V1 window behaviour through the layout table.
- [ ] `make test`; commit.

### Task 3: COMMIT, validation, the frame model and composition from VRAM

**Files:**
- Create: `gfx2_commit.c` (COMMIT, copy window, result), `gfx2_validate.c` (pre-pass: frame descriptor, flow commands, cap, cost), `gfx2_frame.c` (per-edge and vertical-blank steps), `gfx2_compose.c` (raster and scene sources from VRAM)
- Modify: `video_frame.c` (on V2 the tick runs `gfx2_tick`, which reuses the display latch and skips the V1 engines), `video_compose.c` (raster and scene pointers come from the selection)
- Test: `tests/components/gfx2_frame_test.c`

**Interfaces:**
- Produces: `uint32_t gfx2_validate(const uint8_t *set, const uint8_t *state, uint32_t *cost, uint32_t *index)` returning the code 0–9; `void gfx2_tick(uint8_t *state)`; constants `GFX2_BANK_COPY_EDGES` 5120, `GFX2_FRAME_BASE` 64, `GFX2_L_FRAME` 4096, `GFX2_COMMAND_CAP` 4096, `GFX2_FRAME_COST_MAX` 16000000.
- Flow costs: END 1, JUMP 1, CALL 2, RET 2, LOOP 1, ENDL 1, SKIPZ 2. Every other opcode is ENCODING (1) until its stage lands. A zero set costs 64 + 1 + 4,096 = 4,161.

- [ ] Tests: a zero commit validates with cost 4,161 and becomes PENDING exactly 5,120 edges after the COMMIT edge; a COMMIT during the window is refused Busy; a working-bank access first presented in the window takes two wait edges; a backward JUMP reports TARGET at its index; a LOOP of 255 around an inner LOOP of 255 hits CAP; END inside a LOOP reports NESTING; a frame descriptor flip bit without its valid bit reports DESCRIPTOR at index 0; with STOP cleared the first vertical blank starts a frame, raises source 9 and increments FRAME_STARTED; the frame completes at `e_vb + C` and publishes at the next vertical blank, toggling a flipped pair; a COMMIT written on a vertical-blank edge is not activated on that edge; a completion on a vertical-blank edge publishes on that edge; ONCE sets STOP at the start; GRAPHICS_RELEASE in a copy window discards the commit without touching COMMIT_RESULT; a V2 machine composes the raster from VRAM at the front raster binding.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: The CPU bus contract and SYSTEM_FEATURES bit 3

**Files:**
- Modify: `hardware/cpu/cpu_state.h` (bus contract field), `hardware/cpu/cpu.c` (`cons32_cpu_configure`, reset default 8), `hardware/cpu/list_control.c` (SYSTEM_FEATURES reads 15 under contract 9), `hardware/include/cons32.h`, the machine-state validity check
- Test: `tests/components/cpu_list_bus_test.c` (extend) or a new `cpu_contract_test.c`

**Interfaces:**
- Produces: `uint32_t cons32_cpu_configure(void *state, uint32_t bus_contract)` returning 1 for 8 or 9, else 0; reset and program load preserve it.

- [ ] Tests: a reset CPU reads SYSTEM_FEATURES 7; after `cons32_cpu_configure(cpu, 9)` it reads 15; `cons32_cpu_configure(cpu, 10)` returns 0 and changes nothing; `cons32_cpu_reset` keeps 9.
- [ ] Implement. The CPU snapshot carries the field in Stage 5; until then a V2 machine is not snapshotted.
- [ ] `make test`; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
