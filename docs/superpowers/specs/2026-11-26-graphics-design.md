<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 mixed-mode graphics design

**Date:** 2026-11-26 · **Status:** reference implementation complete under [Plan G1](../plans/2026-11-26-graphics-device.md) · **ADR:** [0013](../../adr/0013-graphics-device.md) (proposed)

## Intent

CONS-32 has one 640 × 480 indexed framebuffer and an 80 × 30 text plane ([peripherals v2](../../../spec/devices/mmio-v2.md)). Games written in HolyC32 and C need moving scenery and large animated objects without redrawing every pixel through the CPU. A desktop needs more room than 640 × 480. This design adds both and keeps every existing program, image and observable behavior unchanged:

- **A second raster mode** at 1024 × 768, using the same raster palette.
- **A scene engine.** It is inspired by the Game Boy Advance but uses an original register layout. Two tilemap backgrounds and up to 128 sprites built from shared 8 × 8 4-bit tiles are rendered into a double-buffered scene of up to 640 × 480 with its own palette.
- **Scene presentation.** The scene appears full-screen or in a clipped, keyed rectangle on either raster, so desktop pixels can cover a game window.

The work is software-first. The C17 reference model and the Odin emulator are the deliverables. The MiSTer DE10-Nano is a future target, and it constrains memory placement and rendering throughput.

**Success.** A demo draws a 1024 × 768 desktop with a game window. The window shows original scrolling scenery and a large rotating sprite, and a foreground desktop panel covers part of it. The same composed frame appears in SDL and in a headless PPM export, byte for byte. `make test` and `make test-desktop` pass.

## Goals

- 640 × 480 (legacy) and 1024 × 768 indexed raster modes, each with its own framebuffer address range.
- 8 × 8 4-bit tiles shared by both backgrounds and the sprites, 16 palette banks of 16 entries, and index 0 transparent.
- A 256-entry scene palette that is independent of the raster palette.
- Two scrolling backgrounds. BG1 can instead use fixed-point affine rotation and scaling.
- 128 sprites, each a rectangular grid of up to 64 × 64 tiles (512 × 512 source pixels). Each has a position, pivot, priority, flips and an optional affine transform.
- A sprite budget of 393,216 candidate samples per render, with deterministic behavior when a scene exceeds it. Backgrounds have a separate fixed budget.
- A double-buffered scene target that is published at virtual vertical blank. Write timing is exact, and snapshots restore a scene in progress.
- Scene presentation at 1× or 2× nearest-neighbor, either full-screen or inside a clip rectangle on either raster, with a raster palette-index key.
- A vertical-blank interrupt source, a C/HolyC32 platform header, SDL and headless export through one composition path, and separate measurements of guest timing and host wall-clock cost.

## Non-goals

- Blitter, DMA or line-drawing hardware. The CPU still draws raster pixels itself.
- Scanline raster effects such as mid-frame register changes, HDMA or per-line scroll. Scene inputs are sampled once per render.
- Blending, mosaic, windows inside the scene or 8-bit tiles.
- A text plane at 1024 × 768. Text mode remains a 640 × 480 feature.
- MCP tools for graphics. `memory_read` already refuses device ranges. A `video_inspect` tool is a follow-up.
- Changes to the CPU, microcode or native ISA.

## Anti-goals

- A model that an FPGA could not reproduce, such as free reads of main RAM, floating point, unbounded work per frame or results that depend on host timing.
- Copying a real console's register map, documentation or artwork.
- Any change to legacy guest-visible behavior when the new registers are left at reset values.

## Constraints

- **The C17 model owns all device state and deterministic rendering.** That includes the final composition of raster, scene and text into RGB, so SDL and the headless export cannot diverge. **Odin owns** scheduling, routing the new bus window, SDL presentation and file export ([coding standard](../../coding-standard.md)).
- Device state lives in the caller-owned canonical byte array. There are no globals, allocation or I/O in the model, and work per edge is bounded.
- Files stay under 300 lines and functions under 60 where practical, with hard limits of 400 and 100. `machine.odin` is at 286 lines, so the clock edge moves to its own file before it grows. `tests/components/test_devices.c` is at 346 lines, so the graphics tests get their own files.
- Versions: **ABI v9**, **snapshot v7**, **peripherals v4** and **bus memory v3**.

## Approaches considered

1. **Render at vertical blank in zero guest time.** This is the simplest model, but it hides render cost from the guest and no FPGA can do it. Rejected.
2. **A scanline renderer with live VRAM, as on the GBA.** It is faithful to classic hardware and allows raster effects. Mid-frame writes would become timing-dependent tearing, and the model would have to simulate scanline timing for every layer. Rejected for v1. Raster effects can come later as an explicit feature.
3. **Chosen: submit, busy, ready, publish.** The guest submits a finished scene description. The device renders it into the back buffer over a deterministic number of edges computed from the workload. While it renders, tile and map RAM refuse writes, so the hardware's progressive reads and the model's atomic render see the same inputs. The scene becomes visible at the first vertical blank after it is ready. This bounds FPGA work, makes timing guest-visible and keeps snapshots simple.

## Design

### Address map (bus memory v3)

Bus memory v3 adds a second device window. Everything else in [bus memory v2](../../../spec/bus/memory-v2.md) is unchanged.

| Range | Device | Wait edges before READY | Access edges |
| --- | --- | --- | --- |
| `F0000000–F005FFFF` | Peripherals (v2 and v3 devices, plus video registers at `F005C000`) | 0 | 2 |
| `F0100000–F02FFFFF` | **Graphics memory window** | **1** | **3** |

The graphics window takes one wait edge, like RAM, because every board places this memory in SDRAM or DDR (see [FPGA mapping](#fpga-mapping-de10-nano)). The legacy 640 × 480 framebuffer stays in the 0-wait peripheral window at `F0000000`, so the timing of existing programs is unchanged.

| Address | Bytes | Contents | Writable while rendering |
| --- | --- | --- | --- |
| `F0100000–F01BFFFF` | 786,432 | 1024 × 768 framebuffer, row-major, one raster palette index per byte | Yes |
| `F0200000–F023FFFF` | 262,144 | Tile RAM: 8,192 tiles × 32 bytes | **No** |
| `F0240000–F0247FFF` | 32,768 | BG0 map: up to 128 × 128 entries × 2 bytes | **No** |
| `F0248000–F024FFFF` | 32,768 | BG1 map | **No** |
| `F0250000–F0251FFF` | 8,192 | Sprite table: 128 descriptors × 64 bytes | Yes |
| `F0252000–F02523FF` | 1,024 | Scene palette, working copy: 256 words, RGB in bits 23:0 and the high byte ignored | Yes |

Each region supports the four byte lanes, as the framebuffer does. Any other address in the window returns ERROR. A write refused while rendering returns ERROR and changes nothing. Reads are always allowed.

### Raster modes

**RASTER** selects 0 (640 × 480, the reset value) or 1 (1024 × 768). Both framebuffers always exist and are always writable. RASTER only chooses which one presentation shows. Both use the raster palette at `F0050000`. RASTER takes effect immediately, like MODE.

- In raster 0, composition is exactly today's: framebuffer, then the scene window if enabled, then the text plane by MODE.
- In raster 1 the text plane is not shown. MODE, text RAM and font RAM keep their values and stay accessible.
- Pointer events (type 2) carry raster coordinates. The 10-bit fields already cover 0–1023 and 0–767.

### Video registers

The registers occupy `F005C000–F005C0FF` and take aligned full-word accesses. An unassigned offset, a wrong direction, an out-of-range value or a set reserved bit returns ERROR and changes nothing. "Latched" registers are copied to a display copy at every vertical blank, and composition reads only the display copies. Reads return the working value.

| Offset | Register | Access | Meaning | Reset |
| --- | --- | --- | --- | --- |
| `000` | STATUS | R | Bits 1:0 render state: 0 idle, 1 busy, 2 ready. Bit 2: the last render dropped sprites | 0 |
| `004` | SUBMIT | W | Write 1 to render the scene. ERROR unless idle or if the value is not 1 | — |
| `008` | FRAME | R | Vertical blanks since reset, modulo 2^32 | 0 |
| `00C` | PUBLISHED | R | Scenes published since reset, modulo 2^32 | 0 |
| `010` | RASTER | R/W | 0 or 1 | 0 |
| `014` | SCENE_SIZE | R/W | Width bits 9:0 (1–640), height bits 24:16 (1–480) | `01E00280` |
| `018` | BACKDROP | R/W | Scene palette index 0–255 | 0 |
| `01C` | SPRITE_RESULT | R | Last render: sprites drawn bits 7:0, sprites dropped bits 23:16 | 0 |
| `020` | SPRITE_SAMPLES | R | Last render: accepted sprite samples, 0–393,216 | 0 |
| `024` | RENDER_EDGES | R | Last render: its duration D in edges | 0 |
| `040` | BG0_CONTROL | R/W | [Background control](#backgrounds). The affine and wrap bits are ERROR on BG0 | 0 |
| `044` | BG0_SCROLL | R/W | X bits 15:0, Y bits 31:16, unsigned | 0 |
| `060` | BG1_CONTROL | R/W | Background control | 0 |
| `064` | BG1_SCROLL | R/W | As for BG0, used when BG1 is not affine | 0 |
| `068–074` | BG1_PA, PB, PC, PD | R/W | Signed 16.16 matrix, any 32-bit value | PA = PD = `00010000`, PB = PC = 0 |
| `078`, `07C` | BG1_REF_X, BG1_REF_Y | R/W | Signed 16.16 map coordinate of scene origin | 0 |
| `080` | PRESENT_CONTROL | R/W, latched | Bit 0 enable, bit 1 2× scale | 0 |
| `084` | PRESENT_ORIGIN | R/W, latched | Signed X bits 15:0 and Y bits 31:16 in raster pixels | 0 |
| `088` | PRESENT_CLIP_ORIGIN | R/W, latched | Signed X and Y | 0 |
| `08C` | PRESENT_CLIP_SIZE | R/W, latched | Unsigned width bits 15:0, height bits 31:16 | `03000400` |
| `090` | PRESENT_KEY | R/W, latched | Raster palette index 0–255 | 0 |

The scene palette is also latched: the working copy at `F0252000` is copied to the display palette at every vertical blank. The scene palette and the raster palette both reset to the RGB332 boot palette.

### Tiles and palette banks

A tile is 8 × 8 pixels at 4 bits per pixel, 32 bytes, row-major with 4 bytes per row. Pixel (x, y) is the byte at `32t + 4y + x/2`, in the low nibble for even x and the high nibble for odd x. Nibble 0 is transparent. Any other nibble n with palette bank b selects scene palette entry `16b + n`. Tile indices are 13 bits (0–8,191) and wrap modulo 8,192.

### Backgrounds

**Background control** (BGn_CONTROL):

| Bits | Field |
| --- | --- |
| 0 | Enable |
| 2:1 | Priority 0 (front) to 3 |
| 5:4 | Map width code: 0 = 32, 1 = 64 or 2 = 128 tiles. 3 is ERROR |
| 7:6 | Map height code, encoded the same way |
| 10:8 | Tile base block: tile indices start at `1024 × block` |
| 12 | Affine (BG1 only) |
| 13 | Wrap outside the map (BG1 affine only) |

Other bits must be zero.

**Map entries** are little-endian 16-bit values at `2 × (my × map_width + mx)` in the layer's map RAM. Bits 9:0 hold the tile index within the block, bit 10 the horizontal flip, bit 11 the vertical flip and bits 15:12 the palette bank. The tile is `(1024 × block + (entry & 3FF)) mod 8192`. A flip mirrors the pixel within its tile: x becomes 7 − x, and y becomes 7 − y.

**Text layers** (BG0, and BG1 without affine) wrap. For scene pixel (dx, dy):

```text
sx = (dx + SCROLL_X) mod (8 × map_width)
sy = (dy + SCROLL_Y) mod (8 × map_height)
```

**The affine layer** (BG1 with bit 12) maps the center of each scene pixel through the matrix. The arithmetic is exact signed 64-bit, and `floor_div` rounds toward negative infinity:

```text
sx = floor_div(2 × REF_X + PA × (2dx + 1) + PB × (2dy + 1), 2^17)
sy = floor_div(2 × REF_Y + PC × (2dx + 1) + PD × (2dy + 1), 2^17)
```

With the reset matrix and REF = 0, (sx, sy) = (dx, dy) exactly. With wrap set, sx and sy are reduced modulo the map's pixel size into the non-negative range. Without wrap, a sample outside the map is transparent. Products stay below 2^50, so 64-bit arithmetic cannot overflow for any register values.

### Sprites

The sprite table holds 128 descriptors of 16 little-endian words. The table is RAM, so every bit pattern is valid. Reserved bits are ignored, and fields use a size − 1 encoding so no value is invalid.

| Word | Bits | Field |
| --- | --- | --- |
| 0 | 15:0, 31:16 | X, Y: signed scene position of the pivot |
| 1 | 15:0, 31:16 | PX, PY: signed pivot in source pixels |
| 2 | 12:0 | Tile base |
| 2 | 21:16 | Width in tiles − 1 (1–64) |
| 2 | 29:24 | Height in tiles − 1 (1–64) |
| 3 | 0 | Enable |
| 3 | 1 | Affine |
| 3 | 2, 3 | Horizontal flip, vertical flip |
| 3 | 5:4 | Priority 0–3 |
| 3 | 11:8 | Palette bank |
| 4–7 | | PA, PB, PC, PD: signed 16.16, used when affine |
| 8 | 15:0, 31:16 | Affine box left and top: signed offsets from (X, Y) |
| 9 | 10:0, 26:16 | Affine box width − 1 and height − 1 (1–2,048 each) |
| 10–15 | | Reserved |

**Source.** The sprite is a W × H grid of tiles laid out row-major from the tile base. Tile (tx, ty) is `(base + ty × W + tx) mod 8192`, and the source is 8W × 8H pixels, at most 512 × 512.

**Destination box.** The renderer examines only the samples in this box:

- A plain sprite's box is `[X − PX, X − PX + 8W) × [Y − PY, Y − PY + 8H)`.
- An affine sprite's box is `[X + left, X + left + width) × [Y + top, Y + top + height)`, taken from words 8 and 9.

The guest sizes the affine box to cover the transformed sprite. The header provides a helper for that. An explicit box keeps the cost known at submit without division or square roots.

**Sampling.** Each scene pixel (dx, dy) in the box ∩ viewport has ux = dx − X and uy = dy − Y. A plain sprite uses the identity matrix.

```text
sx = floor_div(PX × 2^17 + PA × (2ux + 1) + PB × (2uy + 1), 2^17)
sy = floor_div(PY × 2^17 + PC × (2ux + 1) + PD × (2uy + 1), 2^17)
```

- A sample outside `[0, 8W) × [0, 8H)` is transparent.
- Otherwise, a horizontal flip replaces sx with 8W − 1 − sx, and a vertical flip replaces sy with 8H − 1 − sy. Flips apply to plain and affine sprites alike.
- The pixel is nibble (sx mod 8, sy mod 8) of the tile at (sx / 8, sy / 8) in the sprite's palette bank.

For identity, sx = PX + ux exactly. A 90° matrix (PA = 0, PB = −65536, PC = 65536, PD = 0) maps (ux, uy) to (PX − 1 − uy, PY + ux), a pixel-exact rotation about the corner shared by pivot pixels.

### Layer priority and tie-breaking

The **viewport** is `[0, SCENE_W) × [0, SCENE_H)`. Each scene pixel takes the frontmost opaque candidate. Candidates are ordered by priority value, with 0 in front, and then by kind:

1. Sprites, with the lower descriptor index in front.
2. BG0.
3. BG1.

The backdrop, scene palette entry BACKDROP, lies behind everything. One valid implementation is painter's order: fill the backdrop; then for priority p from 3 down to 0, draw BG1 if its priority is p, then BG0, then the accepted sprites of priority p from the highest index to the lowest. Scene buffers store scene palette indices, and color is resolved at composition.

### Sprite budget

**Budget: 393,216 candidate samples per render.** That equals 1.28 full 640 × 480 screens, or six 256 × 256 sprites.

- **Cost.** A sprite's cost is the area of its box ∩ viewport, counting every examined sample whether transparent, overlapping or outside the source. A disabled sprite costs 0 and is neither drawn nor dropped. A sprite clipped completely costs 0 and is drawn.
- **Acceptance.** At submit, descriptors are walked in index order 0 → 127 with a running total. When an enabled sprite's cost would raise the total above 393,216, that sprite and every later enabled sprite are dropped. A sprite that reaches exactly 393,216 is accepted. Dropping whole sprites in index order means the frontmost sprites at each priority survive, and the outcome does not depend on drawing order.
- **Reporting.** SPRITE_RESULT reports the drawn and dropped counts, SPRITE_SAMPLES the accepted total and STATUS bit 2 whether any sprite was dropped.
- **The background budget** is fixed by construction: at most 2 × SCENE_W × SCENE_H samples, which is 614,400. It cannot overflow, so it needs no drop rule.
- A single sprite costs at most 640 × 480 = 307,200 after clipping, so a lone sprite always fits.

### Frame timing, submission and publication

- **Virtual frame clock.** Every device tick adds 60 to a frame accumulator. When it reaches 16,000,000, subtract 16,000,000 to complete a **vertical blank (VB)**. The first VB is on edge 266,667 after reset, and VBs are 266,666 or 266,667 edges apart. Exactly 60 VBs occur per 16,000,000 edges, which mirrors the sound clock.
- **Render duration.** With B = number of enabled backgrounds × SCENE_W × SCENE_H and S = accepted sprite samples, D = 512 + ⌈B / 8⌉ + ⌈S / 4⌉ edges. The worst case is 512 + 76,800 + 98,304 = **175,616 edges, 65.9 % of a frame**. That leaves at least 91,050 edges per frame to update tiles and maps.
- **Edge order.** Each edge evaluates the bus request, advances the CPU and then ticks the devices. The video tick runs after timers, disk and sound, and before the IRQ levels.

| Event | Edge and effect |
| --- | --- |
| SUBMIT accepted on edge e | The scene renders from the device state as it was before edge e: all earlier writes, and nothing written later. It goes into the back buffer, STATUS becomes busy, and the counters and RENDER_EDGES are updated. The model renders atomically inside this access; the hardware renders progressively. The results agree because tile and map RAM refuse writes while busy and the other inputs are latched at submit |
| Busy countdown | The tick of edge e counts as the first of D edges, as the disk counts its command edge. In the tick of edge e + D − 1, STATUS becomes ready |
| VB tick | (1) Copy the latched registers and the working scene palette to the display copies. (2) If ready, swap the front and back buffers, increment PUBLISHED and return to idle. (3) Increment FRAME. (4) Raise IRQ source 6 |
| Ready on a VB edge | The busy countdown runs before VB in the same tick, so a render that becomes ready on a VB edge publishes on that edge |
| Late render | A render still busy at a VB publishes at the next VB. The previous scene stays visible, and the guest sees FRAME advance without PUBLISHED |

**What a write affects:**

- Writes to tile RAM, map RAM, BG registers, SCENE_SIZE, BACKDROP and the sprite table affect the next SUBMIT.
- Writes to the presentation registers, PRESENT_KEY and the scene palette affect composition from the next VB.
- Writes to RASTER, the framebuffers, the raster palette and text take effect at once, as today.
- While busy, the sprite table, registers and palettes stay writable. The hardware latches the sprite table and registers at submit, so those writes go to the next scene.

**IRQ source 6, vertical blank.** It is set in the VB tick. PENDING, ENABLE and ACK widen to 7 bits (`IRQ_MASK` `7F`). A guest that writes all ones to ENABLE now also enables source 6. This is the one intentional visible change to an existing register, and the specification records it.

### Presentation and composition

The composition `cons32_video_compose` runs in C and is the only path that turns device state into RGB. The raster is R × R' (640 × 480 or 1024 × 768). Pixel (rx, ry) is computed as follows:

1. Start with the raster pixel: index i from the selected framebuffer, colored through the raster palette.
2. Replace it with the scene pixel when all of these hold, using display copies throughout:
   - presentation is enabled;
   - i = PRESENT_KEY;
   - (rx, ry) lies inside the clip rectangle `[CX, CX + CW) × [CY, CY + CH)`;
   - (rx, ry) lies inside the scene rectangle `[OX, OX + s × SCENE_W) × [OY, OY + s × SCENE_H)`, where s is 1 or 2.

   The scene pixel is `front[640 × ((ry − OY) / s) + (rx − OX) / s]`, colored through the display scene palette.
3. In raster 0, draw the text plane on top in MODE 1 or 2 exactly as [peripherals v2](../../../spec/devices/mmio-v2.md#text-mode) defines. MODE 1 is opaque, so it hides the raster and the scene.

SCENE_W and SCENE_H in step 2 are the scene size **of the front buffer**. They are recorded at publish so that a SCENE_SIZE write for the next scene cannot distort the current one.

**Full-screen** is 640 × 480 at scale 1, or 320 × 240 at scale 2, with origin 0, the default clip and the key set to the color the raster is cleared to. **Occlusion** comes from the key. A desktop paints the game window's client area with the key index and draws overlapping panels in other indices, which cover the game.

The text plane is moved from Odin into C so that one function produces every exported and displayed pixel. The existing Odin text tests then become a check of the move.

### Reset and cold initialization

Machine reset is volatile, like the framebuffer:

- The 1024 × 768 framebuffer, tile RAM, maps, sprite table and both scene buffers are zeroed.
- Both scene palettes get the RGB332 boot palette.
- The registers take their reset values. Render state is idle, the front buffer is 0 and the accumulator, FRAME and PUBLISHED are 0.

The block medium and sample RAM are still preserved.

### Device payload v4 and snapshot v7

The graphics block is appended after sample RAM, so every v3 offset is unchanged. `CONS32_DEVICE_BYTES` grows from 10,821,120 to **12,560,128**.

| Payload offset | Bytes | Contents |
| --- | --- | --- |
| 10,821,120 | 256 | Video words, 64 little-endian u32 |
| 10,821,376 | 786,432 | 1024 × 768 framebuffer |
| 11,607,808 | 262,144 | Tile RAM |
| 11,869,952 | 65,536 | BG0 map, then BG1 map |
| 11,935,488 | 8,192 | Sprite table |
| 11,943,680 | 2,048 | Scene palette: working copy, then display copy |
| 11,945,728 | 614,400 | Scene buffers 0 and 1, each with a 640-byte stride |

The payload is 1,739,008 bytes. A v7 snapshot is 29,512,840 bytes with header `43 33 32 53 07 00 00 00`.

| Video word | Field |
| --- | --- |
| 0–17 | Working RASTER, SCENE_SIZE, BACKDROP, BG0_CONTROL, BG0_SCROLL, BG1_CONTROL, BG1_SCROLL, BG1 PA–PD, REF_X, REF_Y, PRESENT_CONTROL, PRESENT_ORIGIN, CLIP_ORIGIN, CLIP_SIZE, KEY |
| 18–22 | Display copies of PRESENT_CONTROL, PRESENT_ORIGIN, CLIP_ORIGIN, CLIP_SIZE and KEY |
| 23 | Render state, 0–2 |
| 24 | Busy edges remaining |
| 25 | Frame accumulator |
| 26, 27 | FRAME, PUBLISHED |
| 28 | Front buffer, 0 or 1 |
| 29–31 | SPRITE_RESULT, SPRITE_SAMPLES, RENDER_EDGES |
| 32 | Scene size of the back buffer, recorded at submit |
| 33 | Scene size of the front buffer, set at publish |
| 34 | Dropped flag (STATUS bit 2) |
| 35–63 | Reserved, zero |

**Restore validation.** Every working and display register must be valid for its write rules. In addition:

- the state must be ≤ 2;
- the state is busy exactly when 1 ≤ remaining ≤ RENDER_EDGES ≤ 175,616, and remaining is 0 when idle or ready;
- the accumulator is below 16,000,000;
- the front buffer is ≤ 1;
- drawn + dropped ≤ 128;
- SPRITE_SAMPLES ≤ 393,216;
- RENDER_EDGES is 0 or 512–175,616;
- the recorded scene sizes are valid SCENE_SIZE values;
- the dropped flag is 0 or 1;
- the reserved words are zero.

Every byte pattern is valid in the framebuffers, VRAM, sprite table, palettes and scene buffers.

**A scene in progress** is either guest writes not yet submitted, which are ordinary VRAM and register state, or a render that is busy or ready. In the second case the back buffer already holds the result, and the state, remaining count and recorded sizes determine the publish edge. A restored machine therefore publishes the same scene on the same edge as an uninterrupted run. The model renders at submit, so there is never a partial buffer to restore.

### ABI v9

Odin checks `cons32_cpu_abi_version() == 9`.

```c
#define CONS32_GFX_BASE UINT32_C(0xf0100000)
#define CONS32_GFX_END UINT32_C(0xf0300000)
#define CONS32_VIDEO_BASE UINT32_C(0xf005c000)
#define CONS32_COMPOSE_MAX_BYTES (UINT32_C(3) * 1024 * 768)

uint64_t cons32_video_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                          uint32_t lanes, uint32_t waited);
uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity,
                              uint32_t *width, uint32_t *height);
uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value);
```

- `cons32_video_bus` serves the graphics window with the `cons32_memory_cycle` wait protocol: it returns 0 until `waited ≥ 1`. The video registers stay behind `cons32_devices_bus`.
- `cons32_video_compose` writes 3 × width × height RGB bytes, row-major, and returns 1. It returns 0 and writes nothing when capacity is too small.
- `cons32_video_peek` returns a register's value as a read would, without side effects, or 0 for an invalid offset.

### Compiler platform header

`compiler/runtime/include/cons32.h` gains the following:

- volatile pointers for every video register and window;
- `CONS32_IRQ_VBLANK (1u << 6)`;
- packing macros for descriptor words, such as `CONS32_PACK_XY(x, y)`, `CONS32_SPRITE_SIZE(base, w, h)` and `CONS32_SPRITE_CTRL(...)`, and for `CONS32_BG_CTRL(...)`.

Include `<cons32_affine.h>` in the C translation units that call `cons32_sprite_affine_box`.
The helper computes a covering box from the matrix and source size using integer arithmetic.
`<cons32_affine.h>` includes the platform declarations and macros from `<cons32.h>`.

HolyC32 programs use the same addresses through its fixed-address devices.

### Hosts

- **Machine.** `clock_edge` moves to `clock.odin` and routes `GFX_BASE..GFX_END` to
  `cons32_video_bus` with `waited`. `frame_size` returns the active raster width and height.
  `frame_rgb` fills the caller's buffer through `cons32_video_compose` and returns whether
  composition succeeded. `run_vblanks(n)` runs until FRAME has advanced n times, or the machine
  halts or faults.
- **Desktop.** The texture and logical size follow the raster and are recreated when it changes. Pointer coordinates are clamped to the raster. New options `--vblanks N` (with `--once`) and `--frame FILE` write the exact bytes uploaded to the texture as a PPM. The host loop is unchanged: CLOCK_HZ / 60 edges per presented frame.
- **Monitor.** `--vblanks N` runs to the Nth VB and prints `Video: frames=… published=… render_edges=… sprite_samples=…`. `--frame` writes the composed size, 640 × 480 or 1024 × 768. `--save` and `--restore` work with `--vblanks`.
- **Measurement.** Guest timing is RENDER_EDGES, FRAME and PUBLISHED, exact and portable. Host cost is reported by `cons32-videobench`, which builds the worst-case scene, then times submit and compose in nanoseconds over N iterations. `make bench-video` runs it outside `make test`, and `make test-graphics` smoke-runs it with one iteration.

### Worst-case workload and footprint

| Quantity | Value |
| --- | --- |
| Background samples per render | 2 × 640 × 480 = 614,400 |
| Sprite samples per render | 393,216 |
| Total samples per render | 1,007,616, about 60.5 M per second at 60 Hz |
| Render duration | 175,616 edges (65.9 % of 266,667) |
| Painter-model scene writes (host) | ≤ 307,200 + 614,400 + 393,216 = 1,314,816 bytes |
| Scanline-hardware scene writes | 307,200 bytes per render, 18.4 MB/s |
| Raster scanout at 1024 × 768 and 60 Hz | 47.2 MB/s |
| Scene scanout | ≤ 18.4 MB/s, with line-buffered 2× |
| Largest sprite | 64 × 64 tiles = 4,096 tiles = 128 KiB, half of tile RAM |
| Graphics device state | 1,739,008 bytes. The device array is 12,560,128 bytes and a snapshot 29,512,840 |

### Initial limits and reasoning

| Choice | Value | Reasoning |
| --- | --- | --- |
| Tile RAM | 8,192 tiles (256 KiB) | A full 512 × 512 sprite (4,096 tiles) plus 4,096 for backgrounds and other sprites. 13-bit indices. It fits a DE10 SDRAM bank comfortably, and as BRAM it would take about 37 % of the device |
| Map entry | 16-bit, 1,024 tiles per layer from a 3-bit block | Halves map RAM against 32-bit entries. Each layer still reaches any tile block |
| Map size | 32, 64 or 128 tiles per side | 128 × 128 is 1024 × 1024 pixels, enough for an affine playfield. Each map is 32 KiB |
| Sprites | 128 | Ample for games at this scale, and 8 KiB of descriptors latches cheaply in BRAM |
| Sprite budget | 393,216 | Owner-agreed. More than one full-screen sprite, so a single sprite never drops |
| Renderer throughput | Backgrounds 8 samples per edge, sprites 4 per edge, 512 edges overhead | Worst case fits in 66 % of a frame. It implies a renderer around 4–8× the CPU clock, which is plausible at 64–100 MHz on Cyclone V. **To measure** |
| Matrix precision | 16.16 signed, full 32-bit range | 8.8 precision drifts by up to 2 pixels across 512 source pixels. 16.16 keeps error under 1/128 pixel |
| Rounding | One floor of the exact sum at the pixel center | Exact identity and exact 90° rotation. One rounding step is simple to reproduce in RTL |
| Graphics window waits | 1 edge (3-edge access) | Same as RAM, since the memory is SDRAM or DDR on any board. **To measure** against arbitration with scanout |
| PRESENT_KEY reset | 0 | A machine whose framebuffer is cleared to 0 shows the scene everywhere inside the clip once presentation is enabled. The demo uses its own key |

### FPGA mapping (DE10-Nano)

The DE10-Nano has a Cyclone V 5CSEBA6 with about 5.5 Mbit of M10K block RAM (about 690 KB), a 1 GB DDR3 shared with the HPS, and on MiSTer an SDRAM add-on of 32–128 MB. These figures are to be confirmed against the board documentation at FPGA time.

- **BRAM** holds the sprite table and its latch (16 KiB), both palette copies plus the raster palette (3 KiB), line buffers (two 1,024-entry index-and-priority lines) and a small tile cache.
- **SDRAM** holds tile RAM, the maps, both scene buffers and both framebuffers (2,035,712 bytes, about 1.94 MiB). Peak traffic is about 60 M tile fetches per second, mostly cache hits, plus about 85 MB/s of scanout and scene writes. A 16-bit SDRAM at 100+ MHz has the headroom, but arbitration needs measurement.
- **Rendering** in hardware is per scanline into a line buffer with a priority tag, which gives the same per-pixel result as painter's order. A pre-pass over 128 descriptors computes box costs and acceptance before line rendering starts.
- **1024 × 768 at 60 Hz** needs a 65 MHz pixel clock, or MiSTer's framebuffer scaler path. The choice is deferred.

## Testing strategy

- **C component tests** use hand-computed pixel fixtures: the bus and refusal rules, timing edges, text, affine and wrapped backgrounds, plain and affine sprites, flips, priority ties, viewport clipping at negative coordinates, the exact budget boundary, composition with key, clip and scale, and snapshot validation.
- **Odin tests** cover the routing wait edges, the legacy text composition unchanged after the move to C, and a save during a busy render whose restore publishes on the same edge with identical composed bytes.
- **Integration tests** cover a compiled C fixture, the demo export with pixel probes, a monitor save and restore that matches a straight run byte for byte, and in the desktop's dummy driver the presented bytes matching the monitor export (`cmp`).

## Open measurements

### Host benchmark

Measured on 26 November 2026 (Australia/Melbourne) on an arm64 MacBook Pro (Mac17,6,
Apple M5 Max, 48 GB) running macOS 26.6.2 (25G83). The toolchain was Xcode 27.2 (27B52),
Apple Clang 21.0.0 (clang-2100.4.1.1) with the Makefile's default C optimization `-O2`,
Odin `dev-2026-06:285f6d87b` and GNU Make 3.81.

Each invocation of `make bench-video` reports the median of 60 iterations. It times SUBMIT with
two 640 × 480 backgrounds and the full 393,216-sample sprite budget, then separately times
composition of the 1024 × 768 raster after the scene publishes. Guest stepping and file output
are outside the host timing intervals.

| Run | `render_ns` | `compose_ns` |
| --- | ---: | ---: |
| 1 | 3,119,771 | 758,916 |
| 2 | 3,063,979 | 759,146 |
| 3 | 3,084,437 | 758,750 |
| Median of the three runs | **3,084,437** | **758,916** |

The two medians sum to 3.843 ms, below the 4 ms target for render and composition at 60 Hz
on this host. With CPU emulation included, slower hosts may miss 60 Hz in the desktop's
worst-case workload. Tests check the benchmark workload without asserting host durations.

### Deterministic guest timing

All three runs reported `render_edges=175616`. This is the exact worst-case guest render
duration, about 65.9% of one virtual frame. `FRAME` counts virtual vertical blanks and
`PUBLISHED` increments when a ready scene becomes visible at a vertical blank.

### Remaining measurements

1. The renderer throughput constants (8, 4 and 512) against a real line renderer's clock on the Cyclone V.
2. The graphics window wait count under scanout contention.
3. Tile RAM placement: BRAM against SDRAM with a tile cache.
4. The 1024 × 768 scanout path on MiSTer.
5. Whether 393,216 samples and 128 sprites suit the first real games.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
