<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBGFX guest ABI v3

**Status:** Draft. It is the library side of
[ADR 0038 §7](../../docs/adr/0038-graphics-v2-contract.md#7-software-owner) and is written ahead
of its implementation. Items marked *ruling* were decided by the writer and are listed under
[Rulings](#rulings).

LIBGFX v3 puts a driver layer under the calls of [LIBGFX v1](libgfx-v1.md) and
[v2](libgfx-v2.md). A hardware session binds a **V1 driver** or a **V2 driver** when it opens, by
the graphics device the machine carries. Programs call only LIBGFX, so the same binary runs on
either device. Every v1 and v2 call keeps its name, arguments and status values. This page gives
the driver layer, what each call does under the V2 driver, the few places where a caller can
observe a difference, and the new calls. Its companion,
[the V2 frame builder](libgfx-v3-frames.md), gives the lists, descriptors and uploads the V2
driver produces.

**The v1 and v2 calls are frozen** (owner, 2026-12-11:
[ADR 0038 §9](../../docs/adr/0038-graphics-v2-contract.md#9-amendment-the-v1-style-libgfx-calls-are-frozen-owner-2026-12-11)).
They stay on both drivers as a compatibility layer and are not extended. A new graphics feature
is a call of the V2-native interface, under [New calls](#new-calls). What this page gives for a
v1 or v2 call under the V2 driver is compatibility for an existing call, [the queue](#the-queue)
included.

The header `<cons32_gfx.h>`, the object `/SYS/LIB/LIBGFX.O` and the
[guest device ABI](guest-device-v1.md) are unchanged apart from the additions under
[New calls](#new-calls).

## The driver layer

- **Detection.** `gfx_open` and `gfx_open_begin` read
  [SYSTEM_FEATURES](../devices/mmio-v12-system.md) once, after their argument checks. Bit 3 set
  binds the V2 driver. Bit 3 clear binds the V1 driver. A machine that predates the register is a
  V1 machine, and the library does not read it there. The binding lasts until `gfx_close` and is
  made again at the next open.
- **One library.** Both drivers are in the one object. No build flag, link option or call selects
  between them, and a program cannot bind a driver the machine does not have (*ruling G1*).
- **The V1 driver** is LIBGFX v2 as it stands: the registers of
  [peripherals v13](../devices/mmio-v13.md), CPU-mapped graphics memory, the Blitter and its
  queue. Nothing it does changes.
- **The V2 driver** touches no retired address. It builds command lists, descriptors and
  pixel programs in the working banks, moves data through the
  [upload window](../devices/mmio-v14-upload.md) and paces on COMMIT and the frame counters of
  [peripherals v14](../devices/mmio-v14.md).
- **Shared code.** The palette, the presentation registers, the Display Copper, the raster
  regions, the glyph plane, the text plane, damage lists and the fixed-point helpers reach block
  RAM and registers that both devices keep at the same addresses. They are one implementation and
  are not driver calls.
- **Pane sessions bind no driver.** See [Pane and scene sessions](#pane-and-scene-sessions).

### The identity rule

The same sequence of LIBGFX calls must produce the same composed frame on both drivers, byte for
byte, at every point where the program has presented and the frame has been published. The
composed frame is what `cons32_video_compose` returns
([ABI v22](c-odin-v22.md#composition)). The V1 device is the oracle.

**The exception is frame timing.** The vertical blank on which a result becomes visible, the
number of edges a call takes, and the values of counters that count frames or flips may differ.
Everything else that differs is listed under [What callers observe](#what-callers-observe). The
rule holds for scenes that fit the machine's TRAM, as [residency](#residency-and-capacity) states.

## The V2 driver's model

V1 drawing is immediate: a call returns once its pixels are in graphics memory. The V2 device has
no immediate path. Every pixel is written by a command list that runs as a frame. The V2 driver
therefore works in *batches* (*ruling G2*).

- **A batch** is the drawing recorded since the last flush: transfers to the raster and to
  bitmaps, in call order, and at most one scene.
- **A flush** turns the batch into one frame. The driver writes the working set, writes COMMIT,
  and lets the list run exactly once, with ONCE set. Nothing free-runs: between frames the device
  is stopped, so no list ever runs twice and an XOR drawn once is applied once.
- **Flushes happen** at `gfx_present`, `gfx_flush`, `gfx_scene_submit`, `gfx_queue_submit` with
  0 (not with `CONS32_GFX_AT_VBLANK`), `gfx_wait_frame` in a direct session, `gfx_close`, when a batch is full, and before a call that
  needs the batch's result or its memory: `gfx_bitmap_free` of a bitmap the batch names, or an
  upload to one, which must not overtake the blits recorded before it.
- **One frame at a time.** A flush closes the batch. The next drawing call waits until that frame
  has started, which is at the next vertical blank unless an earlier frame is still running.
- **Drawing lands on the draw page.** A batch names "the raster", not a page. The list resolves it
  to the back page when its frame starts, so a batch recorded while an earlier frame is in flight
  draws on the page that frame's flip frees, as a V1 buffered session does.

A program that draws and then presents sees the V1 result. The model changes when the work is
done, not what it does.

**The step forms** (*ruling G13*). A `_begin` call never sleeps. `gfx_fill_begin`,
`gfx_rect_begin`, `gfx_line_begin` and `gfx_blit_begin` record their transfers and return
`CONS32_DEVICE_OK` at once, as they do in a pane session. When the batch cannot take them yet,
because the earlier flush has not started or the batch is full, they return
`CONS32_DEVICE_PENDING` and `gfx_step` tries again. `gfx_open_begin`, `gfx_close_begin`,
`gfx_present_begin` and `gfx_wait_frame_begin` are operations that `gfx_step` advances, with
`CONS32_GFX_WAIT_FRAME` as their wait. A synchronous drawing call sleeps instead, and with
interrupts off returns `CONS32_DEVICE_BUSY`, changing nothing.

**The exception** (owner, 2026-12-11, *ruling G14*) is `gfx_line_begin` of a line that the driver
steps, called with interrupts off. When its runs cannot all be recorded in one batch it returns
`CONS32_DEVICE_BUSY`, with none recorded and no operation admitted, and not
`CONS32_DEVICE_PENDING`. The V2 hardware does not guarantee when a frame finishes. So with
interrupts off, a call that cannot be recorded whole returns busy instead of promising to
complete later.

- **Whole or nothing.** A call records all of its transfers in one batch or none: the fills of an
  outline, and with interrupts off every span of a `gfx_buffered_bands` call (*ruling G14*). A
  call with more spans than a frame has transfer slots needs a wait between frames, so with
  interrupts off it is always busy.
- **A line the driver steps** ([the frame builder](libgfx-v3-frames.md#building-the-owner-part))
  may take more transfers than a batch has left. Its operation then keeps what it has recorded
  and goes on from there after the next frame starts, so no pixel is drawn twice. With
  interrupts off the call cannot wait for that frame, and it never polls: the driver counts the
  line's runs first and records them all in one batch, or returns `CONS32_DEVICE_BUSY` with none
  recorded, as `gfx_buffered_bands` does (*ruling G14*). `gfx_line_begin` with interrupts off
  does the same. A line with more runs than a frame has transfer slots is then always busy.
  The count walks the line only as far as the clip's far side, and the record only the pixels
  inside the clip. The rule costs every line under the V2 driver one store and one test: the
  driver decides once, when the call begins, whether it must step the line, keeps the answer,
  and tests it in the step. It reads the interrupt state only for a line that it steps, and with
  interrupts off such a line also pays the counting walk.

## The calls under the V2 driver

Each row gives what the V2 driver does. Arguments, validation, clipping and status values are
those of v1 and v2 unless [What callers observe](#what-callers-observe) says otherwise.

| Call | Under the V2 driver |
| --- | --- |
| `gfx_open`, `gfx_open_begin` | Takes the kernel claim as v1 does, writes GRAPHICS_RELEASE, waits for the frame state IDLE, sets RASTER, and publishes an empty frame whose frame descriptor names the session's raster pair and the scene pair, so the display shows the session's pages |
| `gfx_close`, `gfx_close_begin` | Flushes, waits for publication, restores the saved presentation controls, writes GRAPHICS_RELEASE and leaves the device stopped |
| `gfx_clip`, `gfx_blit_mode`, `gfx_damage_*`, `gfx_progress`, `gfx_cancel` | Library state, as v1 |
| `gfx_fill`, `gfx_pixel`, `gfx_hline`, `gfx_vline` | One `FILL` transfer in the session's logic mode |
| `gfx_rect` | Up to four `FILL` transfers that share no pixel, so each perimeter pixel is visited once. A rectangle one row high or one column wide has fewer pieces, and so has one that the clip cuts |
| `gfx_line` | One `LINE` transfer, clipped by its destination surface. It draws the [v11 line](../devices/mmio-v11.md#line), as every V1 path does |
| `gfx_buffered_bands` | One `FILL` per clipped row span, in record order |
| `gfx_blit`, `gfx_blit_key` | One `COPY` or `KEY` transfer between surfaces. A copy within one surface uses the V1 overlap order, so it keeps pre-copy values |
| `gfx_expand` | One `EXPAND` transfer from the bitmap's VRAM surface |
| `gfx_text`, `gfx_text_begin` | The string's glyph rows are packed into one 1-bit image in RAM, uploaded, and drawn with one `EXPAND`. In a logic mode other than replace, opaque text is a `FILL` of its box and then a transparent `EXPAND`, as in [raster text](libgfx-v2.md#raster-text) |
| `gfx_font_reload` | Discards the driver's RAM copy of the font rows. A glyph's rows are copied from Font RAM on its first use after open or reload, as in v2 |
| `gfx_bitmap_alloc`, `gfx_bitmap_free` | Allocates from, and returns to, the bitmap heap in VRAM. Handles, slots, generations and the stride rule are v1's |
| `gfx_bitmap_upload`, `gfx_bitmap_upload_begin` | An upload to the bitmap's VRAM extent. The stepped form takes its rows in the slices `gfx_progress` gives, as v1, and sends a chunk when its buffer is full |
| `gfx_raster_copy` | An upload of the rows to a staging area, then one `COPY` to the raster in replace mode |
| `gfx_queue_begin`, `gfx_queue_add`, `gfx_queue_submit` | Entries are transfers, held apart from the batch and appended to it at submit. A submit with 0 then flushes without waiting, and one for the vertical blank leaves the entries for the batch's next flush. See [the queue](#the-queue) |
| `gfx_present`, `gfx_present_begin` | Flushes with the raster flip bit set and waits for publication |
| `gfx_wait_frame`, `gfx_wait_frame_begin` | Waits for the next FRAME count, as v1. In a direct session it flushes first |
| `gfx_palette_set`, `gfx_palette_get`, `gfx_scene_palette_set`, `gfx_scene_palette_get` | Shared code: the palette memories are unchanged |
| `gfx_tile_upload` | An upload to the tile store in VRAM, at `32 × first` |
| `gfx_map_upload` | An upload to the layer's map store in VRAM, at `2 × first` |
| `gfx_scene_size`, `gfx_scene_background`, `gfx_scene_sprite`, `gfx_sprites_disable` | Validate as v1 and store the V1 register or descriptor value in the driver's scene record in RAM |
| `gfx_scene_compose`, `gfx_reveal` | Shared code: the presentation registers are unchanged |
| `gfx_scene_submit` | Applies the [sprite budget](#the-sprite-budget), plans [residency](#residency-and-capacity), adds the scene to the batch with the scene flip bit and flushes without waiting. The fence is the frame's |
| `gfx_scene_poll`, `gfx_scene_wait` | PENDING until the scene's frame is published, then OK |
| `gfx_copper_begin`, `gfx_copper_move` | Library state, as v1, with the same target and ordering rules |
| `gfx_copper_commit`, `gfx_copper_disable`, and their `_begin` forms | Display domain: shared code over the kept banks and DISPLAY_COPPER. Scene domain: the list is kept in RAM and compiled into row tables at the next `gfx_scene_submit` |
| `gfx_region_set`, `gfx_glyphs`, `gfx_glyph_cell`, `gfx_glyph_cells`, `gfx_glyph_rows`, `gfx_glyph_move`, `gfx_glyph_load` | Shared code |
| `gfx_display_capture`, `gfx_display_prepare`, `gfx_prepared_*` | As v1: the display stage is kept in v14 |
| `gfx_tile_upload_prepare` | `CONS32_DEVICE_FAULT_UNAVAILABLE`: the sequencer has no tile endpoint in v14 |
| `gfx_sin`, `gfx_cos`, `gfx_fixed_mul`, `gfx_matrix_mul`, `gfx_sprite_box` | Unchanged |

## What callers observe

These are all the differences a caller of v1 and v2 calls can observe under the V2 driver.

1. **Drawing is deferred.** A drawing call returns when its command is recorded. Its pixels exist
   after the next flush. Order is kept. LIBGFX has no call that reads a pixel, so this is visible
   only through timing and through the two items below.
2. **Direct sessions show drawing at flush points.** The V2 device cannot write a visible page.
   A direct session draws on the back page, flips at each flush, and begins its next frame by
   copying the changed rectangles from the new front page, so the session still has one logical
   raster. Under V1 a direct pixel is visible as soon as it is written. Under V2 it is visible
   at the publication after the next `gfx_present`, `gfx_flush`, `gfx_wait_frame` or `gfx_close`.
   A direct program must call one of them before it waits for input (*ruling G3*).
3. **Presenting takes longer.** `gfx_present` returns after its frame is published. A frame
   starts at a vertical blank and is published at the first vertical blank after it completes, so
   a present takes at least one frame interval and usually two blanks from the call. A loop of
   draw and `gfx_present` runs at up to 30 Hz. A loop of draw, `gfx_flush` with the flip flag and
   `gfx_frame_wait` for the start runs at up to 60 Hz.
4. **Fences.** In a buffered session `gfx_present` returns the session's count of raster
   publications, from 1, where V1 returns the hardware's flip count. In a direct session it
   returns the FRAME count at publication, and at least one vertical blank after the call, as
   under V1, also when there was nothing to flush. Both remain opaque values that only increase.
5. **Logic modes run on the Blitter.** Every pixel of every drawing call, in direct and buffered
   sessions alike, goes through the Blitter's logic stage. The V1 driver draws some of them on
   the CPU, reading the destination. The bytes are the same. `gfx_raster_copy` and uploads still
   store their bytes as they are.
6. **`gfx_raster_copy` is an upload.** Its checks are v2's. The copy is whole or absent: a
   changed route gives `CONS32_DEVICE_CONFLICT` at the call with nothing written, never a
   partial copy. It costs the upload, about 2.6 edges a byte, plus one frame.
7. **Uploads go through the window.** `gfx_tile_upload`, `gfx_map_upload`, `gfx_bitmap_upload`
   and `gfx_raster_copy` push words into the upload window. While a frame is in flight the
   synchronous calls wait for it. With interrupts off, or from a `_begin` form's step, they return
   `CONS32_DEVICE_BUSY` instead and write nothing. A device refusal part-way returns
   `CONS32_DEVICE_REFUSED` with the earlier chunks written, as the profiled transfers of v1 do.
8. **Tiles and maps are not CPU memory.** `MOVER` and `MOVEK` to tile RAM through
   `cons32_block.h`, which [v2 scene sessions](libgfx-v2.md#scene-sessions) allow, fail on a V2
   machine, whose map has no tile RAM. The address is unmapped
   ([bus memory v9, ruling R1](../bus/memory-v9.md#rulings)), so the access is a bus error, trap
   reason 12, which ends the program. It is not a flagged device refusal that the program could
   test for (*ruling G18*). Programs use `gfx_tile_upload`.
   **Migration.** A v2 program that fills tile RAM or a map with `cons32_copy_rect`,
   `cons32_fill_rect` or `cons32_copy_rect_key`, as a scene session's lessee may, must call
   `gfx_tile_upload` or `gfx_map_upload` instead before it runs on a V2 machine. No status warns
   it: the first such access ends the task.
9. **Scene admission.** `gfx_scene_submit` returns `CONS32_DEVICE_BUSY` while a frame is in
   flight or a commit is not yet latched, where V1 tests the renderer and the Blitter. It returns
   `CONS32_DEVICE_NO_SPACE`, drawing nothing, for a scene that can be neither resident nor
   streamed ([residency and capacity](#residency-and-capacity)).
   - **A submit may take more than one frame.** A scene that must load more than 26 extents at
     once, as one with thirty sprite sheets that were never shown, first runs frames that only
     load, each about two vertical blanks, and `gfx_scene_submit` waits for them. With
     interrupts off it cannot wait: it commits the first such frame and returns
     `CONS32_DEVICE_BUSY`, and a submit after that frame's publication goes on, so a caller
     that retries always gets its scene (*ruling G22*).
   - **A busy call may have committed a frame.** The frames that only load or place, which a
     `gfx_scene_submit` or a `gfx_map_upload` with interrupts off commits before it returns
     `CONS32_DEVICE_BUSY`, carry what the batch has drawn, as a scene's frame does, and in a
     direct session the raster flip. That drawing may so be shown a frame or two before the
     scene (*ruling G22*).
   - **The caps of a part** are `CONS32_DEVICE_NO_SPACE` too, for a scene that V1 draws. A scene
     part may decode 2,048 commands, hold 510 list words and cost 8,000,000 edges
     ([the frame builder](libgfx-v3-frames.md#the-plan)). The decoded commands are the ones that
     bind: the band body is decoded once for every band, ten times for a 640 × 480 scene on
     32,768 bytes of output TRAM, and it holds one `DRAWD` for each accepted sprite and one `PROG`
     wherever painter's order goes from a plain sprite to an affine one or back. So 128 sprites
     whose kind changes about 62 times or more in that order are refused, where 128 of one kind
     fit with room to spare. The owner accepted this case on 2026-12-11.
   - **A batch in the scene's slots.** A scene joins the batch's frame while the batch has at most
     63 transfers. With more, the batch's transfers lie in the slots that the scene's sprites
     take, so the submit commits the batch, without a flip, and returns `CONS32_DEVICE_BUSY`
     until that frame is published (*ruling G19*).
   - **The scene calls are not busy for a frame in flight.** `gfx_scene_size`,
     `gfx_scene_background`, `gfx_scene_sprite` and `gfx_sprites_disable` store into the scene
     record in RAM, which the submit reads. They return `CONS32_DEVICE_OK` while a scene's frame
     is in flight, where the V1 driver returns `CONS32_DEVICE_BUSY` until the renderer is idle
     (*ruling G19*). While a stepped operation of the session is admitted they return
     `CONS32_DEVICE_BUSY`, as under V1.
   - **The scene record** is about 7 KiB of the program's heap, taken by the session's first
     scene call, which returns `CONS32_DEVICE_NO_SPACE` when the heap has no room. It starts as
     the V1 registers are at reset: 640 × 480, backdrop 0, both layers and every sprite disabled.
     The V1 registers keep what an earlier session wrote. A program must set what it uses
     (*ruling G20*).
   - **A map entry at an odd place.** A `gfx_map_upload` that starts or ends on an odd entry
     keeps that entry for the next scene's frame, sixteen of them at most. With no place left,
     the call commits a frame that only places them and waits for its publication, so it may
     take two vertical blanks (*ruling G21*). With interrupts off it commits that frame and
     returns `CONS32_DEVICE_BUSY`, and the same call succeeds once the frame is published
     (*ruling G22*). The call makes sure of a place for each of its odd entries before it keeps
     either, so that frame places none of the call's own, and a call that fails keeps no entry
     of its own waiting: after a busy call at most whole words of its range are written, as
     item 7 states for every upload.
     `gfx_scene_submit` places the kept entries first, with the loads that fit beside them,
     when they and the scene's loads are together more than the 26 transfers of a scene part.
     `gfx_close` places the entries that still wait, by one more frame, so the map store has
     them for the next session, as V1's maps do.
10. **A scene and a present are separate frames** unless the present is recorded before the
    submit. V1 shows both on one blank only when the scene is ready by then, so neither device
    promises it.
11. **Blitter state is gone.** There is no BLIT_STATUS, BLIT_EDGES or interrupt source 7.
    Progress hints are `CONS32_GFX_WAIT_NONE` and `CONS32_GFX_WAIT_FRAME` only. The V1 band rule
    does not apply, and one transfer may cover a whole page.
12. **`gfx_bitmap_free`** flushes and waits when the batch or the frame in flight names the
    bitmap. It returns `CONS32_DEVICE_BUSY` only where it cannot wait.
13. **Raster contents across sessions.** The driver keeps one page pair for each raster size,
    shared by its direct and buffered modes. V1 keeps direct and buffered storage apart. A program
    must not rely on raster contents from an earlier session (*ruling G4*).
14. **The Display Copper latches later during a frame.** While a frame runs, the selection is not
    latched ([v14 ruling R5](../devices/mmio-v14.md#rulings)), so a display `gfx_copper_commit`
    may wait more than one blank.
15. **`gfx_tile_upload_prepare`** is unavailable, as the table states.
16. **No pixel read-back.** No LIBGFX call reads raster or bitmap pixels, on either driver. The
    V2 device has no path from VRAM to RAM until the download window is specified, so none can be
    added before then.
17. **The step forms of drawing end at once** (*ruling G13*). `gfx_fill_begin`, `gfx_rect_begin`,
    `gfx_line_begin` and `gfx_blit_begin` return `CONS32_DEVICE_OK` when the call is recorded,
    where the V1 driver returns `CONS32_DEVICE_PENDING` and draws in steps. No operation is then
    admitted, so a `gfx_step` or `gfx_progress` that follows returns `CONS32_DEVICE_INVALID`, as
    after any finished operation. A caller steps only while the last result was
    `CONS32_DEVICE_PENDING`, which is correct under both drivers. The wait hint of a pending
    drawing operation is `CONS32_GFX_WAIT_FRAME`, or `CONS32_GFX_WAIT_NONE` inside a commit's copy
    window, never the Blitter's.
18. **A stepped upload can end busy.** A step of `gfx_bitmap_upload_begin` that cannot send its
    chunk, because the window is busy or a frame in flight locks the bitmap, ends the operation
    with `CONS32_DEVICE_BUSY`, as item 7 states. The chunks sent before it stay, and the caller
    begins the upload again.
19. **Stepped text is drawn with its last glyph** (*ruling G16*). A step of `gfx_text_begin`
    takes one glyph, as in v1, and packs it. The string is recorded by the step that takes the
    last glyph. When the batch or the upload window is busy then, that step returns
    `CONS32_DEVICE_PENDING` and the steps after it take no glyph, as the V1 step that waits for
    the last expand does. A `gfx_cancel` before the string is recorded returns `CONS32_DEVICE_OK`
    at once and nothing is drawn, where the V1 driver returns `CONS32_DEVICE_PENDING` and keeps
    the glyphs it drew. With interrupts off, `gfx_text` returns `CONS32_DEVICE_BUSY` and records
    nothing when it would have to wait.
    The owner accepted this difference on 2026-12-11. On V2 a string is one command operation,
    so it cannot be partly drawn: nothing reaches the hardware until COMMIT, and a committed
    frame cannot be stopped.

20. **The queue** (*ruling G17*). An entry is one transfer and is never split into bands, so a
    queue holds 256 entries of any size, where a V1 queue of large entries returns
    `CONS32_DEVICE_NO_SPACE` sooner. `gfx_queue_begin` returns `CONS32_DEVICE_NO_SPACE` when the
    program's heap, not scratch, has no room for the entries. A submit with interrupts off
    returns `CONS32_DEVICE_BUSY` where the V1 driver polls the Blitter. A queue's entries are
    drawn at a flush point, as all drawing is (item 1): a queue for the vertical blank by the
    batch's next flush, and the tail of a queue of more than a frame by the program's next
    flush, frame call or drawing call. A program that submits and then calls none of them never
    gets those entries, where V1 draws the queue at the next vertical blank. `gfx_bitmap_free`
    waits for a queue, as item 12 states, where V1 returns `CONS32_DEVICE_BUSY` while one runs.
    No program may call `BlitWait` on a V2 machine.

### The queue

`gfx_queue_add` validates and clips as v1 and records a transfer. It never splits an entry into
bands, so each entry takes one descriptor of `CONS32_GFX_QUEUE_LIMIT`. An entry is held in RAM,
apart from the batch, until the submit, and keeps the clip, the logic mode and the surfaces of
its add. The session's first `gfx_queue_begin` takes the store for the entries, about 13 KiB,
from the program's heap, and returns `CONS32_DEVICE_NO_SPACE` when it has none. The store is
kept until the session closes.

- **`gfx_queue_submit(0)`** appends the entries to the batch and flushes. It returns when the
  COMMIT is written, without waiting, as v1 returns at admission.
- **`gfx_queue_submit(CONS32_GFX_AT_VBLANK)`** appends the entries to the batch and does not
  flush (*ruling G17*). They are drawn by the batch's next flush, after what was drawn before
  the submit and before what is drawn after it. This is what a caller of the V1 driver sees:
  its `gfx_present` waits for the Blitter, and so for a queue that waits for the vertical blank,
  before it asks for the flip. The entries are therefore on the page that the present shows, on
  both drivers, and under the V2 driver the drawing, the queue and the flip are one frame. A
  queue that fits the batch waits for the program's next flush: the driver does not commit it.
- **The batch.** A submit needs the owner part. While the earlier flush has not started it
  sleeps, for at most a frame, as the V1 submit waits for the Blitter. With interrupts off it
  returns `CONS32_DEVICE_BUSY` instead, and the queue stays open for another submit.
- **A queue of more than a frame** (*ruling G17*). A batch holds 223 transfers, and 63 while a
  scene lessee shares the set. A submit returns with the first batch committed, without a flip,
  and does not wait for a second. A commit that finds a copy window open is tried again until
  it is written. The entries that are left go first into each batch that the session takes
  after it, so later drawing still follows every entry. This holds for either submit flag. The
  driver has no interrupt (*ruling G12*), so the later frames are committed from the program's
  later calls:
  - **A flush.** `gfx_flush`, `gfx_present`, `gfx_wait_frame` in a direct session and
    `gfx_close` first wait until the entries that are left are in a batch, for one frame or
    more, and then commit it. The fence of that flush is the queue's last frame. With interrupts
    off `gfx_flush` returns `CONS32_DEVICE_BUSY` while entries are left.
  - **A frame call.** `gfx_frame_wait` and `gfx_wait_frame` commit the batch that took the last
    entry, without a flip, when the program has not flushed it.
  - **A drawing call** takes the next batch, which takes the entries first.

  A program that calls none of these after the submit leaves the entries undrawn.
- **The entries are one store.** `gfx_queue_begin`, `gfx_bitmap_free` and an upload to a bitmap
  first wait until every entry of the submitted queue is in a batch. Where they cannot wait they
  return `CONS32_DEVICE_BUSY`.
- **Waiting.** `gfx_frame_wait` waits for a queue, on the fence that `gfx_flush` gives after the
  submit. The kernel's `BlitWait` has no event to wait for on a V2 machine, and programs must
  not call it there.
- A scene may be submitted while a queue waits: it joins the same frame or the next.

## The sprite budget

The V2 device has no sprite budget
([command-list ruling C9](../graphics/command-list-v1.md#rulings)). The V2 driver applies V1's
rule in software at `gfx_scene_submit`, so both drivers draw the same sprites.

- **Budget.** 393,216 candidate samples a scene.
- **Cost.** A sprite's cost is the area of its destination box intersected with the scene
  viewport: the plain box, or the affine box of words 8 and 9. A disabled sprite costs 0. A sprite
  clipped away entirely costs 0 and counts as drawn.
- **Acceptance.** The driver walks descriptors 0 to 127 in index order with a running total. When
  an enabled sprite's cost would raise the total above the budget, that sprite and every later
  enabled sprite are dropped. A sprite that reaches the budget exactly is accepted.
- **Emission.** Dropped and disabled sprites get no `DRAWD`. Accepted sprites are drawn in
  painter's order.
- **Reporting.** `gfx_frame_status` gives the drawn and dropped counts and the accepted samples of
  the last submitted scene, on both drivers.

The rule is [peripherals v4's](../devices/mmio-v4.md#sprite-budget) word for word. The backgrounds
need no rule: two layers of at most 640 × 480.

## Residency and capacity

The V1 device holds 8,192 tiles and two 32 KiB maps at once. The V2 device samples only what is
resident in TRAM, whose guaranteed size is 64 KiB of input and 16 KiB of map RAM. The V2 driver
manages residency itself, from the tile and map stores in VRAM, using the sizes the machine
reports. Programs do not ask for it.

- **What a scene needs.** For each enabled background, its 1,024-tile block (32 KiB) and its map
  at the size its control word selects (2 to 32 KiB). For each accepted sprite, its `W × H` tiles.
  For each scene Copper target in use, a row table.
- **When everything fits**, the driver loads what is not yet resident before the bands and leaves
  it resident for later scenes. To make room it evicts what was used longest ago and the scene
  does not need.
- **When it does not fit**, the driver *streams*: it splits painter's order into groups that each
  fit, and inside every band loads again the rows of TRAM that one group wrote over another's.
  What no group writes over is loaded once and stays resident for later frames. The pixels are
  the same and the frame costs more by what the bands load. On the minimum sizes, two
  640 × 480 layers on two tile blocks with sixteen sprites on a third cost about 240,000 edges
  a frame, against 206,000 resident, after a first frame of 390,000: the groups write over
  three rows of each other. Groups that each fill input TRAM with other tiles cost about
  1,400,000 edges each. `gfx_frame_status` reports such a scene as streamed.
- **When one group cannot fit by itself**, for example a 128 × 128 map on a machine with 16 KiB of
  map RAM, `gfx_scene_submit` returns `CONS32_DEVICE_NO_SPACE` and draws nothing (*ruling G5*).
  So does a streamed scene whose groups have more than 26 extents between them.
- **A machine with 512 KiB of input TRAM and 64 KiB of map RAM** fits every V1 scene without
  streaming: V1's 256 KiB of tiles and its row tables need the next power of two. The
  differential oracle runs with at least those sizes.

[The frame builder](libgfx-v3-frames.md#residency) gives the plan in full.

## New calls

All return a `Cons32DeviceStatus`. Records are aligned and caller-owned. Each call works on both
drivers unless it says otherwise, so a program may use them without testing the driver.

| Call | Result |
| --- | --- |
| `gfx_caps(Cons32GfxCaps *out)` | Reports the bound driver and the memory sizes. Needs an open hardware session |
| `gfx_flush(uint32_t flags, uint32_t *fence)` | Starts a frame for the batch and returns its fence without waiting for publication. `CONS32_GFX_FLIP` (1) presents the raster |
| `gfx_frame_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms)` | Waits for `CONS32_GFX_FRAME_STARTED` (1) or `CONS32_GFX_FRAME_PUBLISHED` (2) of a fence |
| `gfx_frame_status(Cons32GfxFrame *out)` | Reports the frame and the last scene |

**`Cons32GfxCaps`** is eight words: the driver (`CONS32_GFX_DRIVER_V1` = 1 or
`CONS32_GFX_DRIVER_V2` = 2), TRAM_INPUT_SIZE, TRAM_MAP_SIZE, TRAM_OUTPUT_SIZE, VRAM_SIZE, the
bytes free in the asset heap, and two reserved words. This is the TRAM size query. The V1 driver
reports 262,144, 65,536, 0, 0 and 0: its tile RAM and maps, and no output buffers, VRAM or heap.

**`gfx_flush`.**

- Under the V2 driver it closes the batch, writes the set and COMMIT, and returns
  `CONS32_DEVICE_OK` with the frame's fence. An empty batch without the flip flag starts nothing
  and returns the fence of the last frame, unless entries of a queue are left.
- **With entries of a queue left** ([the queue](#the-queue), *ruling G17*) it first waits until
  they are all in a batch, which takes a frame for each batch they fill, and then commits the
  last batch and returns its fence: the queue's last frame. An empty batch therefore starts
  frames here. Where the caller cannot wait it returns `CONS32_DEVICE_BUSY` and the caller
  tries again: with interrupts off, or from a step, whose operation stays pending.
- It returns `CONS32_DEVICE_BUSY` when an earlier flush has not started and the caller cannot
  wait: with interrupts off, or while a step operation is admitted. The batch is then as it
  was. With entries of a queue left, busy can follow entries that were already put into a
  batch, or a full batch of them that was committed: they are not taken back, and the next
  call goes on from there.
- A list the device refuses at validation is a library fault. The call that observes it returns
  `CONS32_DEVICE_IO`, and the batch is discarded.
- Under the V1 driver the drawing is already done. Without the flag the call returns OK and the
  current FRAME count. With the flag it requests the flip as `gfx_present_begin` does.
- `gfx_present(&n)` is `gfx_flush(CONS32_GFX_FLIP, &f)` followed by
  `gfx_frame_wait(f, CONS32_GFX_FRAME_PUBLISHED, 0xffffffff)`.

**`gfx_frame_wait`.**

- **Started** means the commit was latched: a frame that runs the batch has begun. The device
  raises its start interrupt then, and the driver observes it through FRAME_COMMIT at each
  vertical blank. The batch's memory may be reused, and the next batch may be flushed.
- **Published** means the frame's result is on screen.
- The timeout is that of `gfx_prepared_wait`: 0 polls, 1 to `0x7fffffff` milliseconds, or
  `0xffffffff` for no limit. The call returns OK when the event has happened,
  `CONS32_DEVICE_PENDING` on a timeout or an unsatisfied poll, `CONS32_DEVICE_CONFLICT` when a
  GRAPHICS_RELEASE or a lost claim discarded the frame, and `CONS32_DEVICE_INVALID` for a fence
  the session did not issue.
- Under the V1 driver, started is true at once and published waits for the flip or the next
  vertical blank.

**`Cons32GfxFrame`** is twelve words: the frame state (0 idle, 1 running, 2 complete), the last
fence issued, the last fence started, the last fence published, the cost in edges of the frame in
flight or last started, the edges remaining, a deferred flag, the last scene's sprites drawn,
sprites dropped and accepted samples, whether that scene was streamed, and one reserved word. The
V1 driver fills the scene words from the V1 registers and zeroes the cost words.

### Uploads: refusal and retry

The upload calls above and the asset upload below share these rules.

- **Chunks.** An upload is sent as chunks, each one OPEN and its pushes, with interrupts off for
  the chunk. A chunk is at most 1,024 bytes (*ruling G6*, provisional until measured). Another
  task's uploads may fall between chunks.
- **Busy is a wait.** While another upload is open or a commit is validating, a synchronous call
  sleeps and tries again. Where it cannot sleep it returns `CONS32_DEVICE_BUSY`. Nothing of the
  chunk was written, and the caller repeats the call.
- **Locked is a refusal.** A destination that a pending or running list references is refused by
  the device at once. Under the driver's own frames this cannot last: the driver tries again
  after each vertical blank, and the lock is gone at the latest when the frame in flight is
  published and the device stops. With a free-running [advanced list](#advanced-access) the lock
  never clears, and the call returns `CONS32_GFX_REFUSED`. The caller uploads to a spare
  allocation and names it in its next commit. A session that has lost its display gets
  `CONS32_DEVICE_CONFLICT`. The driver never waits on a lock that cannot clear.
- **Partial effect.** Chunks sent before a failure stay in VRAM. The range is idempotent, so the
  caller repeats the whole call or the rest.
- **Visibility.** Uploaded bytes are seen by frames flushed after the call returns. The device
  itself defers a frame that would read an unfinished upload.

### Advanced access

These calls are optional and exist only under the V2 driver. Under the V1 driver each returns
`CONS32_DEVICE_FAULT_UNAVAILABLE` and does nothing. They give a program the device's own
interface: VRAM allocations, raw command lists and pixel programs.

| Call | Result |
| --- | --- |
| `gfx_asset_alloc(uint32_t bytes, uint32_t *asset)` | Takes a word-aligned extent of the asset heap; OK, INVALID, NO_SPACE |
| `gfx_asset_free(uint32_t asset)` | Returns it; BUSY while the list in force names it |
| `gfx_asset_address(uint32_t asset, uint32_t *vram)` | Gives its VRAM byte address, for surface descriptors |
| `gfx_asset_upload(uint32_t asset, uint32_t offset, const uint8_t *bytes, uint32_t length, uint32_t *done)` | Uploads bytes under the rules above. `offset` and `length` are multiples of 4. `*done` receives the bytes written |
| `gfx_list_begin(void)` | Enters list mode after flushing; OK, BUSY |
| `gfx_list_words(uint32_t first, const uint32_t *words, uint32_t count)` | Writes list words `first` to `first + count − 1` of the working bank |
| `gfx_list_slot(uint32_t slot, const uint32_t *words)` | Writes the 16 words of descriptor slot 1 to 254 |
| `gfx_list_commit(uint32_t flags, uint32_t *fence)` | Commits the working set. `CONS32_GFX_LIST_REPEAT` (1) lets it free-run; otherwise it runs once. `CONS32_GFX_LIST_FLIP_RASTER` (2) and `CONS32_GFX_LIST_FLIP_SCENE` (4) set the flip bits |
| `gfx_list_result(uint32_t *code, uint32_t *index, uint32_t *cost)` | Gives COMMIT_RESULT's code and word index and COMMIT_COST for the last commit |
| `gfx_list_stop(void)` | Sets STOP and waits for the frame state IDLE |
| `gfx_list_end(void)` | Stops, leaves list mode and forgets what was resident |

- **List mode** gives the program the whole working set except descriptor slots 0 and 255. The
  driver keeps the frame descriptor, so the display pairs stay the session's: a program draws to
  them through surfaces with a display role and asks for flips with the `gfx_list_commit` flags.
  While list mode lasts, the drawing,
  scene, queue and present calls return `CONS32_DEVICE_BUSY`. Uploads, the palette, the shared
  code and the new calls keep working.
- **The contents** are raw words of the [command-list ISA](../graphics/command-list-v1.md) and the
  [pixel-processor ISA](../graphics/pixel-processor-v1.md). LIBGFX does not check them. The
  device does, at COMMIT.
- **A refused commit.** `gfx_list_commit` waits for the copy window to end. A list the device
  refuses returns `CONS32_DEVICE_INVALID`, the previous list stays in force, and
  `gfx_list_result` tells why.
- **Free-running.** With `CONS32_GFX_LIST_REPEAT` the list runs every frame until the next commit
  or `gfx_list_stop`. A commit replaces it at a frame boundary, never part-way.
  `gfx_frame_wait` and `gfx_frame_status` pace it. Uploads to memory the list names are refused,
  as stated above.
- **TRAM** is the program's in list mode. `gfx_list_end` marks everything not resident, so the
  driver reloads what its next scene needs.

## Pane and scene sessions

- **Pane sessions** ([v2](libgfx-v2.md#opening-a-pane-session)) are unchanged on both devices. A
  pane session draws on the CPU into its console's surface in RAM, takes no graphics claim and
  touches no graphics register or memory, so it binds no driver and never reads SYSTEM_FEATURES
  for one. Its drawing, text, presenting and refused calls are v2's. `gfx_caps` and the frame
  calls return `CONS32_GFX_REFUSED` in a pane session, and `gfx_flush` marks damage as
  `gfx_present` does.
- **The owner's pane composition.** The GUI shows a pane with `gfx_raster_copy`, which under the
  V2 driver is an upload of the damaged rectangle and one `COPY`.
- **Scene sessions** ([v2](libgfx-v2.md#scene-sessions)) keep their calls, results and refusals
  on both drivers. Under the V2 driver the lessee and the owner share the one working set, which
  [the frame builder](libgfx-v3-frames.md#sharing-the-set) partitions between them. The lessee's
  `gfx_scene_submit` commits a frame that carries its scene and whatever the owner has flushed
  and not yet started. A scene session may not enter list mode.
- **Lending the screen and task end.** The kernel writes GRAPHICS_RELEASE, which stops the device
  and discards a commit that has not started. The session's later calls return
  `CONS32_DEVICE_CONFLICT`, as when a V1 route changes.

## Verification

`make test-libgfx`, `make test-libgfx-video`, `make test-gfx-demos` and `make test-scene-lease`
run against both machine selections. The V1 run is today's. The V2 run adds a comparison: after
each published present, the composed frame of the V2 machine equals that of the V1 machine running
the same program. Fixtures that read V1 registers or graphics memory directly are ported behind
LIBGFX first, or run on the V1 selection only until the cut-over.

## Rulings

| Ruling | Decision |
| --- | --- |
| G1 | The driver is bound per session from SYSTEM_FEATURES bit 3. Both drivers ship in one object and nothing overrides the choice |
| G2 | The V2 driver batches drawing and runs each batch as one frame with ONCE. It never free-runs a list of its own |
| G3 | A direct session is one logical raster kept on two pages. Its drawing is visible at flush points |
| G4 | One raster pair per size, shared by direct and buffered sessions. Raster contents do not carry between sessions |
| G5 | Residency is automatic. A scene streams when it does not fit and returns `CONS32_DEVICE_NO_SPACE` when one group cannot fit. Backgrounds are resident by whole tile block and whole map |
| G6 | Uploads go in chunks of at most 1,024 bytes with interrupts off. Busy is waited on. A lock that cannot clear is `CONS32_GFX_REFUSED` |
| G7 | `gfx_present` returns at publication, as under V1. `gfx_flush` and `gfx_frame_wait` are the non-blocking pair: neither waits for a publication it was not asked for. `gfx_flush` does wait for the frame before it to start when it has a flip to commit, and, with entries of a spread queue left, until they are in a batch (ruling G17). The second was accepted by the owner 2026-12-11, with G17 and plan ruling L6 |
| G8 | Text is one uploaded 1-bit image and one `EXPAND` per call, with a RAM font cache that keeps v2's reload rule |
| G9 | The new portable calls are `gfx_caps`, `gfx_flush`, `gfx_frame_wait` and `gfx_frame_status`. Assets and raw lists are optional, V2-only, and return `CONS32_DEVICE_FAULT_UNAVAILABLE` under V1 |
| G10 | The sprite budget is applied by the V2 driver at submit and reported through `gfx_frame_status` |
| G11 | Pane sessions bind no driver. Scene sessions share the working set with the owner under the V2 driver |
| G12 | The driver paces on the vertical blank and the frame counters, because frames start and publish only at vertical blanks. It needs no kernel service for interrupt source 9 |
| G13 | Under the V2 driver a `_begin` form never sleeps: a drawing call is recorded at once or becomes an operation that `gfx_step` retries, and open, close, present and wait_frame are stepped operations. `gfx_line_begin` of a stepped line with interrupts off is the exception of ruling G14 |
| G14 | A drawing call records all its transfers in one batch or none. With interrupts off `gfx_buffered_bands` reserves every span first and is busy, recording nothing, when they do not fit, and so does a line that the driver steps, through `gfx_line` and through `gfx_line_begin` alike: it counts its runs first and never polls, and `gfx_line_begin` then returns `CONS32_DEVICE_BUSY` where ruling G13 would have it pending (owner, 2026-12-11). The V2 hardware does not guarantee when a frame finishes, so with interrupts off a call that cannot be recorded whole is busy and does not promise to complete later. With interrupts on, a stepped line resumes where a full batch stopped it, and the bands are recorded span by span |
| G15 | An upload to a locked destination is tried again after each vertical blank, not only once the frame in flight is published: a lock held by the set before the pending one ends when the pending frame starts |
| G16 | Text is whole or absent. The step form packs a glyph a step and records the string with the last one, so a cancelled text operation draws nothing, and a step that cannot record stays pending instead of ending busy. The owner accepted this on 2026-12-11: on V2 a string, or a glyph raster, is one command operation, so it cannot be partly drawn. Nothing reaches the hardware until COMMIT, and a committed frame cannot be stopped. A `gfx_cancel` before the COMMIT therefore discards the uncommitted work and draws nothing |
| G17 | A queue submitted with `CONS32_GFX_AT_VBLANK` joins the batch and is drawn by its next flush, not by a frame of its own after it. The identity rule decides this: under LIBGFX the V1 present waits for a waiting queue before it flips, so the entries show with that present. One that fits the batch waits for the program's flush. A queue that a batch cannot hold, with either flag, is spread over frames: the driver has no interrupt (G12), so the later ones are committed from the program's later calls, by a flush, or by `gfx_frame_wait` or `gfx_wait_frame` for the last batch. Accepted by the owner 2026-12-11 |
| G18 | A CPU write to V1's tile RAM or maps on a V2 machine is a bus error that ends the program, as bus memory v9 rules for every retired range. The Stage 7 plan called it a device refusal that a program survives, which the bus specification does not provide. Task 8 ruling, accepted by the owner 2026-12-11 |
| G19 | `gfx_scene_submit` commits a batch of more than 63 transfers first and is busy until its frame is published. The scene calls that set the record are not busy for a frame in flight; they are still busy while a stepped operation is admitted. Task 8 ruling, accepted by the owner 2026-12-11 |
| G20 | The scene record is taken from the program's heap by the first scene call of a session and starts at V1's reset values. Task 8 ruling, accepted by the owner 2026-12-11 |
| G21 | At most sixteen odd map entries wait for the next scene. One more commits a frame that only places them, and so do a submit whose loads have no transfers left beside them and `gfx_close`. Task 8 ruling, accepted by the owner 2026-12-11 |
| G22 | Where `gfx_scene_submit` or `gfx_map_upload` must first commit a frame that only loads or places, and the caller has interrupts off, the call commits that frame and returns `CONS32_DEVICE_BUSY`, where Task 8 committed nothing. A retry after the frame's publication goes on, so a caller that never enables interrupts is not busy for good. Task 9 ruling, pending the owner's acknowledgement |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
