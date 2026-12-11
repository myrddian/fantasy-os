<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# The V2 graphics library: design

**Status:** Proposed, 2026-12-11; owner decisions D1 to D4 accepted by the owner 2026-12-12.
It designs the V2 library of
[ADR 0038 §10](../../adr/0038-graphics-v2-contract.md): a V2-only static library that a program
links instead of LIBGFX. Items marked *ruling* were decided by the writer and are listed under
[Rulings](#rulings). The owner decisions are recorded under
[Owner decisions needed](#owner-decisions-needed). The implementation plan is
[Graphics V2: the V2 library and the V2-only Stage 8](../plans/2026-12-11-graphics-v2-library.md).

## Owner decisions this design builds in (2026-12-11)

1. Two libraries chosen at link time. The V2 library has one driver, and its open fails on a V1
   machine. It may link the V2 driver's internal objects privately. The kernel links neither.
2. V2 is immediate mode. A program submits its frame every frame. Nothing it draws is restored
   after a hold. Resources it uploaded are reported `LOST` after the graphics epoch changes. The
   kernel saves no graphics state at a hold: a hold raises the epoch and sends the event, and a
   resume publishes one bind frame.
3. A retained command list that the program keeps and resubmits each frame. A text command's
   glyph count can grow. Each command rasters whole or not at all.
4. Interrupt source 10, FRAME_PUBLISHED, raised at publication. Source 9 stays.
5. With interrupts off, a call that cannot complete returns BUSY. A committed frame runs to
   completion and cannot be cancelled.
6. Stage 8 for V2 only: the kernel device layer, `BlitWait` as a real wait for a quiet device,
   no kernel save, and the system's graphics callers on the V2 library.

## Names and build

**Owner decision D1, accepted by the owner 2026-12-12.** The recommendation, used in the rest
of this page:

| Thing | Name |
| --- | --- |
| Library object | `build/libg2.o`, installed as `/SYS/LIB/LIBG2.O` |
| Public header | `<cons32_g2.h>` (`compiler/runtime/include/cons32_g2.h`) |
| Public prefix | `g2_` for calls, `Cons32G2` for types, `CONS32_G2_` for constants |
| Sources | `system/libg2/` |
| Specification | `spec/abi/libg2-v1.md` |

The prefix cannot be `gfx2_`: that is the V2 driver's private prefix, and the library links
those objects, so a public `gfx2_open` would collide with the driver's own. It should not be
`gfx_` either: that is the frozen V1 interface, and `cons32_gfx2.h` is already the device header.

**The build.** `build/libg2.o` is linked by `cons32-ld --library` from the objects of
`system/libg2/*.c` and a fixed list of LIBGFX's V2 driver objects under `build/libgfx-objs/`
([What is reused](#what-of-the-v2-driver-is-reused)). It exports only the `g2_` names. No file
is compiled twice, and LIBGFX's object is built exactly as before.

## The model

- **Immediate.** The library keeps no picture. Every frame the program submits a
  [draw list](#the-draw-list), and the library turns it into one device frame that draws on the
  raster back page and flips. The back page holds an older frame when a frame begins, so a draw
  list draws everything it shows.
- **One drawing path** (*ruling V1*). The draw list is the only way to raster in normal mode.
  There is no call-at-a-time drawing as in LIBGFX. [Raw list mode](#raw-list-mode) is the
  escape to the device's own interface.
- **Always double-buffered.** There is no direct session. Partial frames are never visible.
- **Pipelined, one deep** (*ruling V2*). A frame may be committed while the one before it runs.
  The device starts a pending commit on the vertical blank that publishes the running frame, so
  a program whose frames cost less than one interval runs at 60 Hz. `g2_submit` waits only until
  its predecessor has *started*, which is when the working set and the pending slot are free.
- **Run once.** Every commit uses ONCE with the commit span of the
  [frame builder](../../../spec/abi/libgfx-v3-frames.md#committing-a-frame), so no list runs
  twice. Between frames the device is stopped and the last published picture stays.
- **The working-set layout is kept.** The library writes the owner part of the working set
  with the gates, the gate record and the commit span of the frame builder's rulings F2 and F3,
  and uses the scene transfer slots as an owner with no scene does. It has no scene lessee in
  this design (*ruling V14*): a `LIBG2` program must not call `SceneLease`, and `g2_submit` and
  `g2_raw_begin` return BUSY while `SceneLessee()` is not 0. The layout is kept so that a
  V2-native lessee can be added later without moving anything.

## Status values

Every call returns a `Cons32DeviceStatus`. One value is new, in `<cons32_device.h>`:

| Status | Value | Meaning |
| --- | ---: | --- |
| `CONS32_DEVICE_LOST` | -35 | The graphics epoch changed since the session last held the device. Uploaded resources are gone. See [Holds and the epoch](#holds-and-the-epoch) |

The others keep their meanings: OK, PENDING, NO_SPACE, INVALID, IO (a library fault: the device
refused a list the library built), BUSY (the call would have to wait and cannot, or must not),
CONFLICT (another task has the screen), REFUSED (a lock that cannot clear) and
FAULT_UNAVAILABLE (a V1 machine).

**Interrupts off** (owner decision 5). A call that would have to wait for a vertical blank or a
publication returns `CONS32_DEVICE_BUSY` and changes nothing it does not state. A commit's copy
window, 5,120 edges, is the one wait that is polled to its end, as the shared commit span does
today, because it is bounded and short. `g2_close` with interrupts off returns BUSY while a
committed frame is unpublished, and closes nothing.

## Sessions

| Call | Result |
| --- | --- |
| `g2_open(uint32_t mode, uint32_t flags)` | Opens the session; OK, FAULT_UNAVAILABLE, BUSY, INVALID |
| `g2_close(void)` | Waits for the last committed frame's publication and restores the display controls; the graphics claim stays the task's until it exits |
| `g2_caps(Cons32G2Caps *out)` | Reports the machine and the session |
| `g2_restore(void)` | Acknowledges `LOST` and re-establishes the session on the device |

- **`g2_open`.** `mode` is `CONS32_G2_1024` (0) or `CONS32_G2_640` (1). `flags` are the display
  flags of LIBGFX v1's `gfx_open`, with the same values, since MODE is a kept register.
  1. It reads SYSTEM_FEATURES. With bit 3 clear it returns
     `CONS32_DEVICE_FAULT_UNAVAILABLE` before it takes the claim, reads another register or
     changes any state. This is the only thing the library does on a V1 machine.
  2. It returns BUSY if the task already owns graphics (`GraphicsOwned()` is 1), which is what
     a program that linked both libraries and opened LIBGFX first gets: ADR 0038 §10 allows one
     library, and the loader cannot refuse the pair, since each exports only its own names.
     Otherwise it takes the kernel claim with `GraphicsAcquire`, as LIBGFX v1 does, and declares
     itself with `GraphicsRestores(1)` ([the kernel](#the-kernel-stage-8-for-v2)). A hold key
     pressed between those two calls ends the program, as it ends any borrower that has not
     declared itself. That window of a few hundred edges is accepted.
  3. It writes GRAPHICS_RELEASE, waits for the frame state IDLE, sets RASTER, initialises the
     working set and publishes one empty frame whose frame descriptor names the mode's raster
     pair and the scene pair. It records the graphics epoch.
- **`g2_close`** cannot cancel a committed frame. It waits for it, for at most 64 vertical
  blanks, then writes GRAPHICS_RELEASE and restores the display controls in a guarded span that
  tests ownership alone. While its screen is lent away it writes nothing to the device and
  only ends the session's state. Assets are not freed one by one: the heap is the session's
  and ends with it.
- **`Cons32G2Caps`** is eight words: the library version (1), TRAM_INPUT_SIZE, TRAM_MAP_SIZE,
  TRAM_OUTPUT_SIZE, VRAM_SIZE, the bytes free in the asset heap, the transfers one pass holds
  (223) and the session's epoch.
- **One session per program.** The claim is the task's until it exits, so a second `g2_open`
  in the same program returns BUSY, also after `g2_close`: a program cannot switch between the
  1024 and 640 modes by reopening, as a LIBGFX v1 program can.

## Frames, fences and waits

| Call | Result |
| --- | --- |
| `g2_submit(Cons32G2List *list, uint32_t flags, uint32_t *fence)` | Draws the list as one frame and returns its fence |
| `g2_frame_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms)` | Waits for `CONS32_G2_STARTED` (1) or `CONS32_G2_PUBLISHED` (2) of a fence |
| `g2_frame_status(Cons32G2Frame *out)` | Reports the frame in flight and the last submit |

**`g2_submit`.** Flags: `CONS32_G2_FLIP` (1) presents the raster; `CONS32_G2_WAIT` (2) returns
only at publication; `CONS32_G2_NOWAIT` (4) returns BUSY where the call would sleep, as with
interrupts off. The steps:

1. **The epoch test.** CONFLICT while another task has the screen, LOST after it came back.
2. **The slot.** It waits until the session's previous commit has started
   ([how the library waits](#how-the-library-waits)).
3. **Text.** It uploads the glyph images of changed text commands
   ([text](#text-commands)).
4. **The owner part.** It writes the list words and descriptors that differ from the last
   submit's ([incremental writes](#incremental-writes)).
5. **The commit span**: STOP and ONCE, COMMIT, the copy window, and STOP cleared on an observed
   PENDING. The fence is the commit's stamp. The call does not return with the PENDING span
   open: it yields through the copy window and finishes the span first.

Steps 3 to 5 write the device only in [guarded spans](#guarded-spans).

A draw list that needs more than one device frame is drawn in [passes](#passes), and the fence
is the last pass's.

**What BUSY means here.** Nothing was committed and the list is unchanged. Text images already
uploaded stay uploaded, which is harmless: the next submit finds them current.

**`g2_frame_wait`** returns OK when the event has happened, PENDING on a timeout or an
unsatisfied poll (timeout 0), CONFLICT when a GRAPHICS_RELEASE discarded the commit, LOST when
the epoch changed, and INVALID for a fence the session did not issue. The timeout is LIBGFX
v3's: 0, 1 to `0x7fffffff` milliseconds, or `0xffffffff`.

- *Started* means the commit was latched. The next `g2_submit` will not wait.
- *Published* means the picture is on screen. Source 10 rises in that tick.

**`Cons32G2Frame`** is fourteen words: the frame state, the last fence issued, started and
published, the cost and the remaining edges of the frame in flight, the deferred flag, and of
the last submit its passes, commands drawn, transfers, summed cost, text bytes uploaded and
bank words written, and one reserved word.

### How the library waits

The shared driver objects ask the host for one of two waits. `host.c` maps them so (*ruling
V15*):

| Hint | The library's wait |
| --- | --- |
| `CONS32_GFX_WAIT_NONE`: a commit's copy window, a busy upload window | `TaskYield`. Never a vertical blank: a span that slept past the blank with STOP still set would start every frame a blank late and halve the rate |
| `CONS32_GFX_WAIT_FRAME`: a start, a publication, an upload lock | Read `p` = FRAME_PUBLISHED first. Then, if the frame state is RUNNING or COMPLETE, `GraphicsWait(p)`; otherwise `WaitFrame` |
| `CONS32_GFX_WAIT_BLIT` | Never asked |

`p` is read before the frame state because a publication that fell between the two reads would
otherwise leave `GraphicsWait` asleep until a later publication, which might never come. Every
wait is followed by the epoch test.

### Guarded spans

The reused driver objects hold no test for a screen that changed hands, and a lender is not
held: it runs on while its screen is lent. So the library, not the shared code, makes every
device write safe (*ruling V16*). No shared file changes for it.

- **A guarded span** is: interrupts off (`gfx_irq_save`, which nests, since `host.c` defines
  it), `g2_access`, then the writes, then interrupts restored. `g2_access` is `GraphicsOwned()`
  and the epoch compare, both one word read without the lock. A borrow cannot land inside the
  span, so a span that passed the test writes to a device that is still the session's. A span
  that fails writes nothing and the call returns CONFLICT or LOST.
- **Bank writes.** Each descriptor slot, 16 words, and each run of at most 16 list words is one
  guarded span.
- **The commit.** The library calls `gfx2_commit_start` inside a guarded span of its own. It
  then finishes the PENDING span itself, before it returns and before any other wait: it yields
  until the copy window has ended and calls `gfx2_commit_settle` inside a guarded span. If the
  test fails there, it clears `gfx2_state.settling` and writes nothing: the kernel's release at
  the handover has already discarded that commit. `settling` is therefore
  false whenever `gfx2_wait` or an upload runs, so the shared code's own unguarded settle never
  writes GFX_CONTROL for the library.
- **Uploads.** Assets and text go through `gfx2_upload_step` and `gfx2_pack_send(false)`, one
  chunk and no sleep, in the library's own loop with one guarded span for each chunk. The
  library does not call `gfx2_upload` or `gfx2_upload_rows`, whose loops sleep between
  unguarded chunks. With `false` the shared `send` returns BUSY for a busy or locked window
  instead of reaching `lock_wait`, so its unguarded settle never runs; the library's loop waits
  between chunks with the FRAME hint for a lock and the NONE hint for a busy window, then tests
  again. Bytes that are word-aligned outside the data-stack homes go through
  `gfx2_upload_step`. Others are packed with `gfx2_pack_begin` and `gfx2_pack_add` before the
  span opens, so the span holds only the OPEN and the block store, and are sent with
  `gfx2_pack_send(false)` inside it.
- **Everything else the library writes** is in a guarded span too: `gfx2_set_init` (five list
  words and two slots, one span), the bind frame's slots, each run of at most 16 palette, region,
  glyph or Display Copper words, the presentation and glyph control registers, and
  GRAPHICS_RELEASE.
- **Which test a span makes.** Normal spans test owned and the session's epoch. Three calls use
  a different test, because they run when the epoch is known to have changed:
  - `g2_open` records the epoch right after `GraphicsAcquire` and tests against that.
  - `g2_restore` reads the epoch once at its start, while it owns the screen, and its spans test
    owned and that value. It records the value only at its end, so a borrow during
    `g2_restore` makes the next call return CONFLICT, then LOST, and the program calls
    `g2_restore` again.
  - `g2_close` tests ownership alone. A session that is lent away writes nothing at close: it
    ends the session's state, and the claim ends with the task, as LIBGFX v1's does.
- **`gfx2_route_current`**, which `v2_upload.o` asks, is defined in `host.c` as
  `GraphicsOwned() && GraphicsEpoch() == g2_state.epoch`: owned and the same epoch. With the
  calls above it is asked only from `lock_wait`, which the library never reaches, and from
  nothing else it links. It is defined so the link closes and so that any path missed here
  still fails safe.

What this leaves: a lender that was preempted inside one guarded span cannot exist, because
the span has interrupts off. A lender preempted between spans fails the next one. A failed span
also invalidates the [shadow](#incremental-writes), because the words before it were written and
the ones after it were not.

**What has been checked against the code.** `gfx2_commit_start` (`v2_commit.c`) tests only
`part_owned`, which is OK for an owner with no scene. `gfx2_commit_settle` writes
GFX_CONTROL = ONCE whenever the commit state is PENDING and `settling` is set. `gfx2_wait`
(`v2_fence.c`) and `lock_wait` (`v2_upload.c`) call that settle. `chunk()` makes no ownership
test, and `gfx2_upload` and `gfx2_upload_rows` sleep between chunks. `gfx2_upload_step` and
`gfx2_pack_send` reach `send` with `sleeps` false. `gfx2_set_init` and `gfx2_slot_write` write
the bank with no test. Each nests its own `gfx_irq_save`, which `host.c` defines, so the
library's outer span holds across them. None of these functions needs to change.

**Frame rate.** A frame starts at a vertical blank and is published at the first blank after it
completes. With one frame in flight and one pending, a loop of `g2_submit` alone runs at 60 Hz
while each frame costs under 266,666 edges, and at the cost rounded up to whole blanks above
that. A loop that passes `CONS32_G2_WAIT` runs at half that, as `gfx_present` does.

## Palette and display

These reach block RAM and registers that peripherals v14 keeps. They are small calls of the
library's own, over the same addresses LIBGFX's shared code uses.

| Call | Reaches |
| --- | --- |
| `g2_palette_set(uint32_t which, uint32_t first, const uint32_t *rgb, uint32_t count)`, `g2_palette_get` | The raster palette (`which` 0) or the scene palette (1) |
| `g2_present(const Cons32G2Present *p)` | The presentation registers: control, origin, clip and key, which place the scene pair on the raster |
| `g2_region_set(uint32_t index, const Cons32G2Region *r)` | The raster region table |
| `g2_glyphs`, `g2_glyph_cells`, `g2_glyph_rows`, `g2_glyph_move`, `g2_glyph_load` | The glyph plane, with LIBGFX v1's arguments |
| `g2_glyph_read(uint32_t offset, uint8_t *bytes, uint32_t length)`, `g2_font_read(uint32_t first, uint8_t *rows, uint32_t glyphs)` | Glyph RAM and Font RAM, read (Stage 8 ruling K18, placed here) |
| `g2_copper_commit(const uint32_t *moves, uint32_t count)`, `g2_copper_disable(void)` | The Display Copper: the inactive bank, DISPLAY_COPPER and the wait for its latch |

- The value macros a program passes (`CONS32_COPPER_MOVE`, the target codes, `CONS32_PACK_XY`)
  come from `cons32_gfx_values.h` (Stage 8 ruling K19), which both libraries' headers include.
- The Display Copper is not latched while a frame runs
  ([peripherals v14 ruling R5](../../../spec/devices/mmio-v14.md#rulings)), so
  `g2_copper_commit` may wait more than one blank, and with interrupts off returns BUSY.
- There is no scene Copper call. Row effects on a scene are `ROWTAB` in raw list mode.
- All of this is *content* in the sense of [the epoch](#holds-and-the-epoch): after `LOST` the
  program sends it again.

## Assets

An asset is a word-aligned extent of the asset heap, VRAM `800000` to `VRAM_SIZE − 1`. It is
the only kind of uploaded resource the library has. This is the asset half of Stage 7 Task 12,
with its rulings (L17) and these changes.

| Call | Result |
| --- | --- |
| `g2_asset_alloc(uint32_t bytes, uint32_t flags, uint32_t *asset)` | First fit, 32 handles with a generation; OK, INVALID, NO_SPACE. `CONS32_G2_ASSET_PAGE` (1) starts and ends the extent on 64 KiB upload pages |
| `g2_asset_free(uint32_t asset)` | BUSY while a committed, unpublished frame or a free-running raw list names it |
| `g2_asset_info(uint32_t asset, Cons32G2Asset *out)` | Its VRAM address, bytes, surface description and whether it is lost |
| `g2_asset_upload(uint32_t asset, uint32_t offset, const uint8_t *bytes, uint32_t length, uint32_t *done)` | Uploads under [LIBGFX v3's upload rules](../../../spec/abi/libgfx-v3.md#uploads-refusal-and-retry); `offset` and `length` are multiples of 4 |
| `g2_asset_surface(uint32_t asset, uint32_t width, uint32_t height, uint32_t stride, uint32_t format)` | Describes the asset as a surface, 1 bpp or 8 bpp, so draw commands can name it |

- **Locks.** The device refuses an upload to a 64 KiB page that a pending or running list
  names. `g2_asset_upload` waits for that lock, which ends at the latest when the frame in
  flight is published, and returns BUSY where it cannot wait. A program that submits every
  frame and also uploads to an asset every frame therefore alternates: the upload waits for the
  publication, so such a loop runs at 30 Hz. The way to 60 Hz is two assets used in turn, as
  [ADR 0038 §4](../../adr/0038-graphics-v2-contract.md) states. `CONS32_G2_ASSET_PAGE` keeps one
  asset's lock from delaying an upload to its neighbour.
- **Lost.** After an epoch change every asset is marked lost. The handle, the extent and the
  surface description stay. The mark clears at the first successful `g2_asset_upload` to the
  asset, and the program is responsible for uploading all of it. Drawing from a lost asset is
  not refused: it draws whatever VRAM holds.

## The draw list

The retained command list of owner decision 3. It is the program's memory, linked by the
program, and the library holds no copy of it.

```c
typedef struct Cons32G2Cmd {
    struct Cons32G2Cmd *next; /* the program's link; NULL ends the list */
    uint8_t op;               /* CONS32_G2_OP_* */
    uint8_t mode;             /* logic mode 0 to 3, as BLIT_MODE of v11; bit 7 hides the command */
    uint16_t reserved;        /* zero */
    int16_t x, y;             /* destination origin on the raster */
    int16_t w, h;             /* size; the end point for a line */
    uint32_t color;           /* see the table */
    uint32_t source;          /* an asset handle, CONS32_G2_FRONT, or the glyph pointer of text */
    int16_t sx, sy;           /* source origin; for text the glyph count and the capacity */
    uint32_t lib[3];          /* the library's; zero when the command is made */
} Cons32G2Cmd;

typedef struct { Cons32G2Cmd *first; uint32_t lib[4]; } Cons32G2List;
```

| Op | Draws | Fields |
| --- | --- | --- |
| `CLIP` | Nothing. It sets the clip for the commands after it, until the next `CLIP`. A list starts with the whole raster | `x, y, w, h` |
| `FILL` | A rectangle | `color` |
| `COPY`, `KEY` | A rectangle from a surface asset, or from `CONS32_G2_FRONT`, the picture on screen | `source`, `sx, sy`; the key in `color` |
| `EXPAND` | A 1 bpp asset as foreground and optional background | `color` = fg, bg in bits 15:8, bit 16 opaque |
| `LINE` | The [v11 line](../../../spec/devices/mmio-v11.md#line) from `(x, y)` to `(w, h)`; coordinates −16,384 to 16,383 | `color` |
| `TEXT` | `sx` glyphs of the 8 × 16 font from the bytes at `source`, at `(x, y)` | `color` as `EXPAND`; `sy` the capacity |

- **Whole or not at all.** A command becomes one transfer, or two for opaque text in a logic
  mode other than replace (a `FILL` and a transparent `EXPAND`). Its transfers are always in
  one device frame. A command the clip removes takes no transfer.
- **Clipping** is the frame builder's ruling F10: rectangles are clipped by the library and
  issued on the raster surface, and lines, expands and text under a clip smaller than the page
  draw to a window surface of the clip, so the device clips them with V1's pixels.
- **Results are V1's.** Every transfer is the V1 Blitter operation of the command-list ISA, so a
  draw list and the same LIBGFX calls give the same bytes.
- **Edits.** The program may change any field and any glyph byte, relink, insert and remove
  between submits, and tells the library nothing: every submit reads the whole list
  ([incremental writes](#incremental-writes)). It must not edit a list while a `g2_submit` of
  it is running.
- **The walk is bounded.** The walk counts every node, hidden commands and `CLIP` included. A
  list of more than 16,384 nodes (8 passes of 2,048) returns INVALID and commits nothing. A
  cycle always looks like that, so a cyclic list returns INVALID instead of hanging. Measure
  and submit make the same walk.
- **`g2_list_init(Cons32G2List *list)`** zeroes the library words. `g2_list_measure(list,
  Cons32G2Measure *out)` reports the passes, transfers and cost a submit would take, without
  touching the device.

### Text commands

A text command's glyphs are packed into a 1-bit image and drawn by one `EXPAND`, as LIBGFX v3
ruling G16 has it: a string is one command operation.

- **Growing.** The glyph count `sx` may change from 0 to the capacity `sy` at any submit. The
  capacity is 1 to 128, fixed when the command first appears in a submitted list, and reserves
  the command's place in the atlas. Typed text is one command whose count grows.
- **The atlas** (*ruling V3*). `g2_text_atlas(uint32_t lines)` takes two equal page-aligned
  extents from the asset heap, each a 1 bpp surface 1,024 pixels wide, 128 bytes a row, with 16
  rows for each line: 32 lines to a 64 KiB page. A text command takes a place of
  `4 × ceil(capacity / 4)` bytes by 16 rows. One surface slot names the whole atlas, so the
  number of text commands is not bound by the 13 surface slots.
- **Two copies, used in turn.** A submit names one copy, in every pass, and uploads to it
  before its first pass. The device locks that copy's pages until the submit's last frame is
  published. So the next submit names the other, and a changed text command is uploaded to each
  copy when that copy next comes up: two uploads for each change, on consecutive submits, and
  no wait. This keeps typing at 60 Hz.
- **What changed.** `g2_text_atlas` also takes `128 × lines` bytes of the program's heap, a
  copy of the glyph bytes each place last held. A submit compares a text command's glyphs and
  count with that copy. Where they differ it updates the copy and marks the place stale in both
  atlas copies; the command's library words hold the two marks.
- **The font** is Font RAM's, read into a 4,096-byte RAM cache, a glyph's rows at its first
  use. `g2_font_reload(void)` empties the cache and marks every text command changed.
- **No atlas, or no room in it:** the submit returns NO_SPACE and commits nothing.

### Passes

One device frame of the library holds 510 list words, 223 transfers, 13 surfaces, 2,048
decoded commands and 8,000,000 edges: the owner part's share under the frame builder. A draw list that needs more is drawn in *passes* (*ruling V4*).

- Passes 1 to k − 1 are frames without a flip, which draw the back page and leave the display
  as it is (the frame builder's ruling F8). Pass k carries the flip. The picture therefore
  appears at once, complete.
- A pass ends where the next command's transfers, surfaces or cost would not fit. Commands are
  never split and never reordered.
- Each pass must start before the next is written, so a k-pass list takes at least k blanks.
  With interrupts off, or with `CONS32_G2_NOWAIT`, a list of more than one pass returns BUSY.
- More than 8 passes returns NO_SPACE with nothing committed.
- A submit measures first, so a list is known to fit before its first pass is committed.

### Incremental writes

One rule, with nothing for the program to remember (*ruling V13*): **every submit turns every
command into its transfers again, and writes to the bank only the words that differ from what
the library last wrote there.**

- **The shadow.** The library keeps in RAM what the owner part holds: the 510 list words, the
  nine used words of each of the 223 transfer descriptors and the four of each of the 13
  surfaces, about 10.5 KiB of static storage. A COMMIT leaves the working copy as it was, so
  the shadow stays true from one submit to the next.
- **A submit** walks the list, clips and emits each command into a pass in RAM, and compares
  word by word. An unchanged list writes no bank word. A moved sprite writes the words of its
  descriptor that changed. A command that gains or loses a transfer (a fill moved outside the
  clip, text switched to a logic mode), or that needs a new surface, shifts the list words and
  slots after it, and those differ and are written. Nothing is special-cased.
- **The shadow is invalid**, so that every word is written, after every `gfx2_set_init`
  (`g2_open`, `g2_raw_end`, `g2_restore`), after a submit of more than one pass, whose
  later passes overwrote the part, after any failed guarded span, and after a submit that
  returns anything but OK once it has written a bank word. The library keeps a generation for
  this and checks it first. The kernel's zeroing at a handover is seen as LOST, and the
  `g2_restore` that LOST requires runs `gfx2_set_init`.
- **A shadow word changes only when its span has written it.** So the shadow never claims a
  word the bank does not hold.
- **The result does not depend on history.** Whatever the program edited, touched or not, a
  submit of a single-pass list leaves the owner part equal to a full write of that list. An
  incremental write and a `CONS32_G2_REBUILD` submit commit the same bank words.
- `CONS32_G2_REBUILD` (8) in the submit flags invalidates the shadow for that submit.
- **The cost** is CPU: one emit for each command each frame, whether or not it changed. Task 17
  measures it. If it is too high for long static lists, a later version may let a program mark
  a run of commands unchanged; this version has no such mark, so no edit can be missed.

### How a program draws a frame

```c
static Cons32G2Cmd background = { .op = CONS32_G2_OP_FILL, .w = 1024, .h = 768, .color = 1 };
static Cons32G2Cmd title = { .op = CONS32_G2_OP_TEXT, .x = 16, .y = 16, .color = 15, .sy = 64 };
static Cons32G2Cmd ship = { .op = CONS32_G2_OP_KEY, .w = 32, .h = 32 };
static Cons32G2List list;

void frame(void)
{
    uint32_t fence;
    Cons32DeviceStatus status;

    ship.x = ship_x;                 /* move a command */
    title.sx = typed_count;          /* the text grew */
    status = g2_submit(&list, CONS32_G2_FLIP, &fence);
    if (status == CONS32_DEVICE_LOST) {
        g2_restore();                /* the session is back on the device */
        load_assets();               /* palettes, glyph cells and every asset again */
    }
}
```

The list is linked once (`background.next = &title`, and so on), the atlas is taken once, and
each frame edits what moved and submits. A program that has nothing new to show need not
submit: the last picture stays.

## Raw list mode

The list half of Stage 7 Task 12, renamed and otherwise as
[LIBGFX v3's advanced access](../../../spec/abi/libgfx-v3.md#advanced-access) specifies it.

| Call | Result |
| --- | --- |
| `g2_raw_begin(void)` | Waits for the last frame's publication and enters raw mode; BUSY while a scene lease is held |
| `g2_raw_words(uint32_t first, const uint32_t *words, uint32_t count)` | Writes list words of the working bank |
| `g2_raw_slot(uint32_t slot, const uint32_t *words)` | Writes the 16 words of descriptor slot 1 to 254 |
| `g2_raw_commit(uint32_t flags, uint32_t *fence)` | Commits, in a guarded span, and finishes the PENDING span before it returns. `CONS32_G2_RAW_REPEAT` (1) free-runs; `CONS32_G2_RAW_FLIP_RASTER` (2), `CONS32_G2_RAW_FLIP_SCENE` (4) |
| `g2_raw_result(uint32_t *code, uint32_t *index, uint32_t *cost)` | COMMIT_RESULT and COMMIT_COST of the last commit |
| `g2_raw_stop(void)` | Sets STOP and waits for the frame state IDLE |
| `g2_raw_end(void)` | Stops, leaves raw mode and initialises the working set again |

- The program has all 1,024 list words and slots 1 to 254. The library keeps slot 0, so the
  display pairs stay the session's, and slot 255.
- `g2_submit` returns BUSY in raw mode. Assets, the palette, the display calls, `g2_frame_wait`
  and `g2_frame_status` keep working.
- A refused commit returns INVALID, the previous list stays in force and `g2_raw_result` tells
  why. An upload to memory that a free-running list names returns REFUSED at once.
- TRAM is the program's. This is the only way to tile maps, sprites and pixel programs in this
  version of the library ([not in this design](#not-in-this-design)).
- `LOST` ends raw mode: `g2_restore` leaves it, and the program enters it again.

## Holds and the epoch

The kernel counts changes of the graphics owner in `GraphicsEpoch` and saves nothing
([the kernel](#the-kernel-stage-8-for-v2)). The library tests the epoch and ownership at the
start of every call that reaches the device, and again in every
[guarded span](#guarded-spans).

**Which calls test.** Every call that reads or writes the device or waits for it: `g2_submit`,
`g2_frame_wait`, `g2_frame_status`, `g2_asset_upload`, `g2_asset_free`, the palette and display
calls, `g2_text_atlas`, `g2_font_reload` and the raw calls. These do not, and work in every
state of an open session: `g2_caps`, `g2_close`, `g2_restore`, `g2_list_init`,
`g2_list_measure`, `g2_asset_alloc`, `g2_asset_info` and `g2_asset_surface`. So a program that
got LOST can ask `g2_asset_info` which assets to upload again.

| State | What calls return |
| --- | --- |
| The session owns the screen and the epoch is the one it recorded | Their results |
| Another task has the screen (lent away, or held and not yet resumed) | `CONS32_DEVICE_CONFLICT`. Nothing is written |
| The session owns the screen again and the epoch changed | `CONS32_DEVICE_LOST` from every call that tests, until `g2_restore` |

**What is lost.** Everything outside the program's own RAM:

- every asset's bytes, and the text atlas with them;
- the working set, which the kernel zeroes at each handover, and any commit that had not started;
- TRAM, both raster pages and the scene pages;
- the palettes, the glyph map and glyph RAM, the Display Copper banks and the region table,
  which the other program may have written.

**`g2_restore`** writes GRAPHICS_RELEASE, waits for IDLE, sets RASTER and the presentation and
glyph control registers to the values the session last set (the library keeps those few words
in RAM), initialises the working set, publishes the bind frame, marks every asset lost and
every text command changed, leaves raw mode and records the new epoch. It returns CONFLICT
while another task still has the screen. After it, the program sends its content again:
palettes, glyph cells, Copper list, regions and assets. Its next `g2_submit` then draws the
picture, because the draw list is the picture.

**A lender waits for its events.** CONFLICT returns at once, so a loop that submits again on
CONFLICT spins. A program that lends its screen waits for the type-9 events of
[kernel v6](../../../spec/abi/kernel-v6.md#lending-the-screen), held and returned, before it
calls `g2_restore`.

**Waits end.** A task asleep in `g2_submit` or `g2_frame_wait` is woken by the epoch change and
returns CONFLICT or LOST. A fence issued before the change is never satisfied: waiting on it
returns LOST.

**A held program** does not run, so it sees none of this until `GraphicsResume`. Then it owns
the screen, the kernel has published a bind frame for its raster mode, which shows black, and
its first call returns LOST. The glyph plane is off and the region table is reset, so
`g2_restore` writes the glyph control word the session kept, and the program sends its regions
again.

## The device change: interrupt source 10, FRAME_PUBLISHED

This amends [peripherals v14](../../../spec/devices/mmio-v14.md). The text below is written to
be applied to that file.

**Vertical-blank step 5 becomes:**

> 5. **Publication.** If the frame state is COMPLETE:
>    - for each display pair whose flip bit is set in the active frame descriptor, the front
>      index toggles;
>    - the display bindings are latched from the active frame descriptor;
>    - FRAME_PUBLISHED increments, the frame state becomes IDLE and interrupt source 10 is
>      raised.

**The Interrupts section becomes:**

> Interrupt source 9, FRAME_START, is set in step 6 of the tick that starts a frame (*ruling
> R6*). Interrupt source 10, FRAME_PUBLISHED, is set in step 5 of the tick that publishes a
> frame (*ruling R11*). PENDING, ENABLE and ACK widen to 11 bits, so `IRQ_MASK` becomes `7FF`.
> Sources 0 to 8 keep their rules. Source 7, BLIT, never rises in v14. Guest headers name the
> new bits `CONS32_IRQ_FRAME_START` (`0x200`) and `CONS32_IRQ_FRAME_PUBLISHED` (`0x400`).
>
> - **Every publication raises source 10**: one with no flip bit set, one of a frame that was in
>   flight when STOP or GRAPHICS_RELEASE was written, and one of a restart of the same list.
>   Nothing else raises it. Source 10 and FRAME_PUBLISHED change in the same tick, so after any
>   tick the number of rises equals the increments of FRAME_PUBLISHED.
> - **Order in a tick.** On a vertical-blank edge E that publishes frame n and starts frame
>   n + 1, PENDING gains bit 10 in step 5, bit 9 in step 6 and bit 6 in step 7, all in the tick
>   of E. An interrupt handler that runs after E sees all three.
> - **Meaning for software.** At a publication the pending commit, if any, starts in the same
>   tick, unless STOP is set or an unfinished upload defers it. So after source 10 the pending
>   slot is free and the device accepts the next commit. A commit still in its copy window on
>   the publishing edge is not pending yet: it is not started on that edge, and the slot is
>   not free until it has started. With ONCE the device is then stopped
>   and holds no upload lock unless that start happened.
> - **Sticky, like every source.** PENDING bit 10 stays set until a 1 is written to ACK bit 10.
>   It latches whether or not ENABLE bit 10 is set.
> - **Same-edge rule.** The bus transaction of E precedes the tick of E. An ACK of bit 10
>   written on E clears a rise from an earlier edge, and a publication on E then sets the bit
>   again, so no rise is lost. An ENABLE write on E applies to the tick of E.
> - **Reset** clears PENDING and ENABLE bit 10 with the rest.
>
> This version exposes frame start, through source 9 and FRAME_STARTED, and publication,
> through source 10 and FRAME_PUBLISHED. There is no mid-frame signal. Source 6 still marks
> every vertical blank.

**Rulings table gains:** *R11: the publication interrupt is source 10 and rises at every
publication, in step 5, before the start of step 6 (owner, 2026-12-11).*

**Companions, amended in place** (*ruling V5*). Peripherals v14, snapshot format v19 and ABI
v22 are on `main` as drafts, but nothing outside this branch implements them and no V2
snapshot exists, no word or offset moves, and new versions need not read old images.

- [Snapshot format v19](../../../spec/snapshots/format-v19.md): general register words 22 and
  23 hold 11 sources, bit 10 is FRAME_PUBLISHED, and bits 31:11 are zero. No word is added and
  no offset moves. A snapshot with bit 10 set is valid on a V2 machine and invalid on a V1
  machine.
- [ABI v22](../../../spec/abi/c-odin-v22.md): on a V2 machine `cons32_devices_irq` and
  `cons32_devices_seq_irq_access` use the mask `7FF`. No function changes.
- A V1 machine keeps its 9-bit mask and never sees bits 9 or 10.
- The sequencer reads and acknowledges bit 10 through its interrupt endpoint as it does bit 9.
  It gains no WAIT on it.

**The C17 model.** `IRQ_V2_MASK` becomes `0x7ff`, `enum irq_source` gains
`IRQ_FRAME_PUBLISHED`, `frame_publication` in `gfx2_frame.c` raises it after the counter, and
`gfx2_valid.c` accepts the wider mask. The quiet and replay paths that skip idle edges treat a
publication as an event that raises an interrupt, as they treat a start.

## The kernel: Stage 8 for V2

This replaces the hold, resume and `BlitWait` text of the
[kernel v8 interim section](../../../spec/abi/kernel-v8.md#graphics-v2-machines-interim) and is
written into a new `spec/abi/kernel-v9.md`. V1 machines are unchanged throughout. Of the
[Stage 8 rulings](../plans/2026-12-10-graphics-v2-stage8-kernel.md#rulings), K1, K4, K5, K9,
K11 to K13 and K15 to K21 stand as written; K2, K3, K6, K7, K8, K10 and K14 are replaced by
what follows.

- **The device layer (K1).** `kernel/gfx_device*`, bound once at boot from SYSTEM_FEATURES
  bit 3. Every kernel file that writes a Blitter, queue or buffered-raster register calls it.
- **Interrupts (K3 replaced).** On a V2 machine the kernel also enables source 10, so ENABLE is
  `4E7` after boot. It is `E7` on a V1 machine. Source 9 is not enabled. The handler
  acknowledges source 10 and readies every `GraphicsWait` sleeper, after the frame source's
  handler and before sound's.
- **New exports**, after `PipeOutputAttached`, on both machines:

  | Export | Contract |
  | --- | --- |
  | `U32 GraphicsEpoch(void)` | The count of changes of the graphics owner: a first claim, a borrow, a hold, a resume, a return and an owner's end. One word read without the lock |
  | `I32 GraphicsOwned(void)` | 1 when the caller's task owns graphics now, else 0. One compare without the lock, so it may be called with interrupts off (*ruling V6*) |
  | `U32 GraphicsWait(U32 published)` | Under the lock: returns FRAME_PUBLISHED at once when it differs from `published`. Otherwise sleeps until source 10 or the next epoch change, and returns FRAME_PUBLISHED. On a V1 machine it is `WaitFrame` and returns 0. From the idle task it returns at once. Call it with interrupts on (*ruling V7*) |
  | `I32 GraphicsRestores(I32 on)` | The owner declares that it handles `LOST` itself; 0, or -1 from a task that does not own graphics. See the hold |

  The compare under the lock is what makes `GraphicsWait` safe: a publication cannot fall
  between the caller's test and its sleep. A killed sleeper leaves the list, as for `WaitFrame`.
- **`BlitWait` (K2 replaced).** On a V2 machine the device is *quiet* when the frame state is
  IDLE, the commit state is NONE or REFUSED and the upload state is IDLE. `BlitWait` returns 0
  at once when it is quiet. Otherwise it sleeps a vertical blank at a time and looks again, and
  returns -6 after 64 blanks (K5's bound), which is what a free-running list gives. With
  interrupts off, or from the idle task, it returns 0 or -6 at once. Any task may call it, and
  it tells nothing about whose work it waited for: a task that calls it while another program
  submits a frame every blank gets -6 after about a second.
- **The epoch (K11, K12).** Each handover zeroes both working banks and raises the epoch, which
  also readies every `GraphicsWait` sleeper. There is no `GraphicsPartition` (K10 replaced):
  the bitmap heap and the asset heap belong whole to whoever owns the screen.
- **The bind frame.** Display bindings change only at a publication, so whenever the screen
  passes to a task that was not showing it, the kernel publishes one frame, as the only writer
  (K13), before that task owns the device. Its frame descriptor names the raster pair of the
  new owner's RASTER mode and the scene pair, both valid, with SCENE_SIZE 640 × 480 and both
  flips. Its list is two `FILL`s of colour 0, over the raster back page and the scene back
  page. Without it a 1024 lender that takes the screen back from a 640 borrower would compose
  1,024-byte rows out of a 640 page until its own first frame.
- **The hold (K6 to K8 replaced).** HOLD holds the borrower's tasks and ends their sequencer
  jobs and sound, as kernel v6 steps 1 to 3. Then it keeps the borrower's seven display
  registers, releases (K4), settles (K5), zeroes the working set, restores the lender's seven
  registers, resets the region table and turns the glyph plane off (the borrower's start of
  kernel v6, so the borrower's regions and glyphs do not show over the lender), publishes the
  bind frame for the lender's RASTER, zeroes the working set again,
  makes the lender the owner, raises the epoch and queues `0900xx02`. It takes no pool run and
  copies no memory, so a hold cannot fail for space, and up to four borrowers are held, as on
  V1. The seven registers are the ones the kernel already keeps at every change of owner; they
  are how the resume knows the borrower's MODE and RASTER (*ruling V8*).
- **A borrower's return** to a lender takes the same steps from the release on, in the HOLD
  task, which exists for as long as a screen is lent or borrowed: the dying borrower cannot
  wait for a frame. The lender owns the screen, and gets `0900xx03`, once its bind frame is
  published. An owner's end with no lender is K4 as accepted: the release does not wait.
  Task 12 tests what the text console then shows after an owner of the other raster mode.
- **A borrower that has not declared `GraphicsRestores(1)`** is ended by the hold key, with
  `0901xx03`, as the kernel v8 interim does today. **Owner decision D3, accepted by the owner 2026-12-12.** On a V1
  machine the flag is kept and has no effect.
- **The resume (K14 replaced).** `GraphicsResume` releases and settles, keeps the caller's
  seven registers, zeroes the working set, writes the borrower's seven registers, resets the
  region table and turns the glyph plane off (the lender's text, such as the GUI's glyph-plane
  panes, would otherwise show over the black), writes black
  to entry 0 of the raster palette and of the scene palette, and publishes the bind frame for
  the borrower's RASTER (*ruling V9*). It then zeroes the working set again, makes the borrower
  the owner, raises the epoch, queues `0900xx01` and lets the hold's tasks go. It returns -5
  only if the device refuses the bind frame. The two palette words are a write, not a save: the
  borrower's palettes are lost either way. With entry 0 black in both palettes, both back pages
  filled with 0 and both pairs flipped, a resumed program shows black whatever its kept
  presentation registers enable. GRAPHICS_RELEASE has already turned the lender's Display
  Copper off, so no Copper move rewrites entry 0. A lender's bind frame writes no palette entry:
  kernel v6 already has a lender set its theme again, and entries 0 to 15 may be a console's.
  So a lender sees one flat colour, entry 0 of whatever palette the borrower left, until it sets
  its palette and draws its first frame. It never sees another program's pixels or sheared
  rows.
- **Work in flight (K15).** A frame that is running completes and is published. A commit that
  has not started is discarded by the release. Neither is restored.
- **The callers.** **Owner decision D2, accepted by the owner 2026-12-12.** The recommendation: the system's programs
  keep their LIBGFX build for V1 machines and gain a V2-library build, from the same sources,
  through one small graphics file for each library. The V2 system image carries the V2 builds.
  In this plan those are the GUI, with its full-screen lending, and `system/graphics/vector.c`.
  Kernel consoles are not graphics callers (K20). Pane sessions draw in RAM and touch no
  device, so pane programs, the Lisp shell in a pane among them, keep linking LIBGFX and run
  in the V2 GUI unchanged.
- **What "the system on V2" covers.** Boot, the consoles, the GUI with its text and pixel
  panes, pane programs, lending the screen to a `LIBG2` program, the hold and the resume: none
  of it opens a LIBGFX hardware session. Everything else that opens one stays LIBGFX work
  (owner decision D4). A grep of the tree for `gfx_open`, `GFX-OPEN` and `GraphicsAcquire` on
  2026-12-11 finds these:
  - the Lisp device's whole GFX family in a hardware session (`system/lisp/device/`, with
    `GFX-OPEN`, drawing, bitmaps, text, Copper and scenes), and the Lisp programs that use it:
    `system/lisp/media/GFX.LSP`, `examples/lisp/maze-3d.lsp`, `maze-cute.lsp` and `avdemo.lsp`;
  - `system/graphics/copblit.c` and its users `copper.c` and `logo.c`;
  - Robo Maze, Robo Soccer and Railball (`examples/lisp/robo-maze/`, `robo-soccer/`,
    `examples/railball/`), and the `examples/lisp/maze-cute-*.c` helpers;
  - the guest examples under `examples/graphics/guest/`;
  - the LIBGFX test and benchmark fixtures (`tests/benchmarks/`, `tests/kernel/programs/`,
    `tests/integration/`), which test LIBGFX itself;
  - any full-screen LIBGFX program.

  On the V2 image such a program is not refused: it gets whatever the V1 stream's
  compatibility driver does at that time. That is tolerated and is not a goal or a test of this
  plan. `scripts/graphics-v1-only.txt` lists them, and a check keeps the list equal to what the
  grep finds.

## What of the V2 driver is reused

The library links these LIBGFX objects as they are built today. No interface is shared: the
names stay private inside each library's object.

| Object | What the library uses |
| --- | --- |
| `v2_set.o` | The working-set layout, the gates and the gate record, `gfx2_slot_write`, `gfx2_set_init`, `gfx2_state` |
| `v2_commit.o` | The commit span, the copy-window wait and the PENDING span (frame builder ruling F3) |
| `v2_fence.o` | Stamps, started and published, `gfx2_wait`, `gfx2_idle` |
| `v2_upload.o` | Chunks, OPEN results, retry, the drain test before a commit, the chunk packer |
| `v2_cost.o` | `gfx2_cost` and `gfx2_charge`, the cost and memory charge of a transfer |
| `v2_flight.o` | Which surface addresses unpublished frames name, for `g2_asset_free` |

**The seam** (*ruling V10*). Those objects call seven names that LIBGFX defines elsewhere:
`gfx_irq_save`, `gfx_irq_restore`, `gfx_wait`, `gfx_timeout_frames`, `gfx_scene_owned`,
`gfx_row_transfers` and `gfx2_route_current` (in `v2_session.c`, which is not linked), and they
read `gfx_state.scene`. The library defines all of them in `system/libg2/host.c`, including
LIBGFX's `internal.h` privately. Its `gfx_wait` is [the table above](#how-the-library-waits),
its `gfx_scene_owned` answers for an owner that is never a lessee, its `gfx2_route_current` is
owned and the same epoch, and its `gfx_row_transfers` is the one line that `blit_v2.c` has.
The library tasks therefore edit no file under `system/libgfx/`, and Task 2's first step
checks the list of names against the linker.

**The shared code is called only where it is safe across a handover**
([guarded spans](#guarded-spans)): `gfx2_commit_start` and `gfx2_commit_settle` inside the
library's spans, `gfx2_upload_step` and `gfx2_pack_send(false)` for chunks, `gfx2_slot_write`
inside a span, and `gfx2_wait`, `gfx2_started` and `gfx2_published` with `settling` false.
`gfx2_commit`, `gfx2_upload` and `gfx2_upload_rows` are linked and not called.

**Reused as specification, not as objects:** the VRAM map, the descriptor slot classes, ruling
F10's window surfaces, F8's flush without a flip, the upload rules, and Task 12's asset heap
and list-mode rules.

**Not reused:** the batch, the sessions, the drawing calls, the queue, text, the bitmap heap
and everything of scenes, residency and streaming. They carry the V1 calls' shapes: direct
sessions and the page sync, the step forms, V1's scene record. The bitmap heap, the tile and
map stores and both staging areas of the VRAM map are LIBGFX's and the library never writes
them.

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| V1 | The draw list is the only drawing path in normal mode. There is no call-at-a-time recording | A recording front end over the same passes is one more file |
| V2 | One frame in flight and one pending. `g2_submit` waits for its predecessor's start, not its publication | Waiting for publication instead is a flag; it halves the rate |
| V3 | Text lives in a two-copy atlas named by one surface, 128 bytes a row, 32 lines a page. A text command's capacity is fixed at 1 to 128 glyphs | A single copy would make each text change wait a frame; per-command surfaces would cap text at about 12 commands a pass |
| V4 | A draw list larger than a frame is drawn in up to 8 passes, with one flip at the end. Commands are never split | Refusing such a list instead loses nothing visible but caps a frame at 223 transfers |
| V5 | Snapshot format v19 and ABI v22 are amended in place for the 11-bit mask | If the owner wants new versions, two specification files and two version constants change |
| V6 | `GraphicsOwned` is a new export. The library cannot ask with `GraphicsAcquire`, which would borrow | One more export |
| V7 | `GraphicsWait` takes the caller's last FRAME_PUBLISHED and compares it under the lock. An epoch change also ends it | A wait without the compare can sleep through its own publication |
| V8 | A hold keeps the borrower's seven display registers and nothing else | Without them the resume cannot name the borrower's raster pair |
| V9 | A bind frame fills the raster and scene back pages with colour 0 and flips both. The kernel publishes one for the new owner's RASTER at a resume, at a hold and at a borrower's return, after resetting the region table and turning the glyph plane off. At a resume it also writes black to entry 0 of both palettes, so a resumed program shows black, not another program's pixels, until its first frame. A lender after a hold or a return shows one flat colour, entry 0 of the palette it finds | Without the palette words "black" is the lender's entry 0; without the scene fill the lender's scene shows through; without the glyph plane off the lender's text shows; without the lender's frame a change of raster mode shows sheared rows |
| V10 | The library defines LIBGFX's seven host names and its `gfx_state` itself, so the shared objects are linked unchanged and no file of LIBGFX is edited | Renaming them behind a seam header edits six shared files while the V1 stream works on them |
| V11 | `g2_restore` puts back the registers the session set and no memory contents | A program that forgets its palette shows wrong colours after a hold |
| V12 | A lost asset stays allocated, and the mark clears at the first upload to it | A stricter rule would track the uploaded ranges of every asset |
| V13 | Incremental writes compare against a RAM shadow of the owner part. A command has no revision count and the program marks nothing. The reviewer's alternatives were a `rev` the program must bump, whose missed bumps are seen or not by accident, and a hash, which can collide | About 10.5 KiB of RAM in every `LIBG2` program, the atlas's glyph copy from the heap, and one emit for each command each frame |
| V14 | No scene lessee under `LIBG2`. Calls that would share the set return BUSY while a lease is held. The working-set layout is kept for a later V2-native lessee | Scene panes wait for that lessee (owner decision D4) |
| V15 | A copy window and a busy upload window are waited with `TaskYield`. A frame wait reads FRAME_PUBLISHED, then tests the frame state, then sleeps in `GraphicsWait` or `WaitFrame` | Sleeping a blank in the copy window halves the frame rate |
| V16 | Every device write of the library is in a span with interrupts off that first tests ownership and the epoch. The PENDING span is finished before a call returns | A lender preempted in a submit or an upload would write into the borrower's working set or assets, or clear the borrower's STOP |

## Owner decisions needed

| | Question | Recommendation |
| --- | --- | --- |
| D1 | The library's name, header and prefix | `LIBG2.O`, `<cons32_g2.h>`, `g2_` ([Names and build](#names-and-build)) |
| D2 | A program links one library, so a program moved to the V2 library no longer opens on a V1 machine. Are the system's programs moved in place, or built twice? | Built twice from the same sources until the cut-over. The V1 builds and every V1 suite stay untouched, and the V2 image carries the V2 builds. `make bench-gui` is the gate for the `draw.h` indirection: the V1 GUI must be no slower, within noise, than before it |
| D3 | With no kernel save, a LIBGFX program that is held before the V1 stream delivers its own restore would resume onto a zeroed device | A borrower is held only if it called `GraphicsRestores(1)`, which the V2 library does at open and LIBGFX will do when its restore exists. Until then the hold key ends such a borrower, as the kernel v8 interim does today. On a V1 machine the flag is kept and has no effect: the V1 hold saves and holds every borrower, as now. Kernel v9 says so |
| D4 | The V2 library has no scene interface beyond raw list mode and no scene lessee (ruling V14), and only the GUI and `vector.c` get V2 builds. Every other program that opens a LIBGFX hardware session stays LIBGFX work and runs on a V2 machine only through the V1 stream's compatibility driver: the Lisp device's whole GFX family outside a pane and the Lisp programs that use it, `copblit.c` with `copper.c` and `logo.c`, Robo Maze, Robo Soccer, Railball, the guest examples and the LIBGFX test fixtures ([the full list](#the-kernel-stage-8-for-v2)). The GUI's scene panes have no lessee, so scene-pane programs do not run in the V2 GUI | Accept for this plan, and design a V2-native scene builder and lessee afterwards. The V2 GUI shows "not available" in a scene pane until then. A V2 build of the Lisp device's raster calls is the natural next caller once the draw list exists |

The reviewer agreed with all four recommendations. All four were accepted by the owner
2026-12-12, as recommended. They were asked before Task 2: D1 is Task 2's names, and D4
decides what Tasks 15A to 16 build.

## Conflicts with existing specifications

1. **LIBGFX v3 "Advanced access" and ruling G9** make the asset and list calls LIBGFX calls
   that return `CONS32_DEVICE_FAULT_UNAVAILABLE` under the V1 driver. ADR 0038 §10 moves them
   to the V2 library. The section and the ruling should be withdrawn from LIBGFX v3 and point
   at `libg2-v1.md`. `Cons32GfxCaps`'s asset-heap word then reports 0.
2. **Peripherals v14** says "no publication interrupt", gives `IRQ_MASK` as `3FF` and 10 bits.
   Snapshot v19 and ABI v22 repeat the 10 bits.
3. **LIBGFX v3 ruling G12 and plan ruling L11** say the driver needs no interrupt service.
   They stay true of LIBGFX. Stage 8 ruling K3 ("source 9 never enabled, ENABLE `E7`") is
   replaced for V2 machines.
4. **Kernel v8's interim section** has `BlitWait` return 0 at once, and the hold end the
   borrower. LIBGFX v3 item 20 and "The queue" say programs must not call `BlitWait` on V2.
   Both change with kernel v9.
5. **The frame builder's VRAM map** reserves `600000–7FFFFF` for the kernel's screen save,
   which no longer exists. The reserve stays unused in this plan, so the asset heap keeps
   its 8,388,608 bytes on a minimum machine, and its use is decided at the cut-over. Stage 8 rulings
   K7, K8 and K10 and Tasks 3 to 5 of the Stage 8 plan (partitions, the reserve, copy frames)
   are void.
6. **Stage 8 ruling K12** has LIBGFX detect a lost working set from frame-descriptor word 5.
   The V2 library uses the epoch alone. The two agree, but K12's text is LIBGFX's.
7. **Stage 8 ruling K18** adds `gfx_font_read` and `gfx_glyph_read` to LIBGFX, which ADR 0038
   §9 freezes. This design puts the read calls in the V2 library. Whether LIBGFX also gains
   them is the V1 stream's question.
8. **Two heaps overlap between programs.** The frame builder says the stores, the bitmap heap
   and the raster pages "keep their contents between sessions". With no kernel save and no
   partitions that holds only while one program owns the screen.
9. **ADR 0038 §10** lists "replay of a held program's drawing" among the V2 library's later
   work. The owner moved replay to the V1 library. The proposed §11 strikes it.
10. **Stage 7 Task 12's tests** use the `gfx_asset_` and `gfx_list_` names and `list_mode_gates`
   tests LIBGFX calls in list mode. The plan restates them for the V2 library.

## Not in this design

- A V2-native scene interface and a V2-library scene lessee (D4).
- Drawing to an asset as a render target.
- An image command that uploads from RAM each frame. Programs use assets.
- Reading pixels back: the device has no download window.
- A wait on source 9. A start is seen at the vertical blank that brings it.

## Proposed text for ADR 0038 §11

For the controller to apply. Its link is written relative to `docs/adr/`, where it will live.

> ### 11. Amendment: the V2 library, the publication interrupt and holds without a save (owner, 2026-12-11)
>
> Decided by the owner on 2026-12-11. It amends §6 item 8 ("The first version exposes only
> frame start and publication"), §10 ("designed after Stage 7", and "replay of a held
> program's drawing" among the V2 library's later work) and the Consequences entry "Kernel"
> ("Graphics save, lend and resume move pages with Blitter VRAM-to-VRAM copies").
>
> - **The V2 library is immediate.** A program keeps a list of raster commands and submits it
>   every frame. Each command rasters whole or not at all; a text command's glyph count may
>   grow, and a string is one command. The library keeps no picture, and nothing a program drew
>   is restored for it. Its design is
>   [the V2 library design](../superpowers/specs/2026-12-11-v2-library-design.md), and its
>   contract is `spec/abi/libg2-v1.md`.
> - **A publication interrupt.** The device raises interrupt source 10, FRAME_PUBLISHED, in the
>   tick that publishes a frame. Source 9, FRAME_START, stays. Publication is when the device
>   can take the next commit, so the kernel enables source 10 and wakes graphics waiters on it,
>   and the library commits when it wakes. Peripherals v14 specifies the edge.
> - **The kernel saves no graphics memory.** A hold raises the graphics epoch and sends the held
>   event. A resume raises it again. Whenever the screen passes to a task that was not showing
>   it (a resume, a hold, a borrower's return), the kernel publishes one bind frame for that
>   task's raster mode: both back pages filled with colour 0 and both pairs flipped. At a resume
>   it also writes black to entry 0 of both palettes, so a resumed program shows black. The
>   kernel copies no page, bank, palette or TRAM and reserves no VRAM. "Saves nothing" means
>   graphics memory: the hold keeps the borrower's seven display registers (MODE, RASTER and
>   the five presentation registers), as the kernel already keeps them at every claim, which is
>   how it knows the raster mode to bind.
> - **A lender keeps running** while its screen is lent. The V2 library tests ownership and the
>   epoch with interrupts off before each of its device writes, so a lender writes nothing to a
>   borrower's device.
> - **Replay is the V1 library's.** §10 listed "replay of a held program's drawing" among the
>   V2 library's later work. That is struck: the V2 library replays nothing, and the V1 library
>   restores a V1-style program by its own design.
> - **Lost resources.** After the epoch changes, the V2 library reports `LOST`: everything the
>   program uploaded or wrote to graphics memory is gone, and the program sends it again.
> - **Interrupts off.** A call that would have to wait for a frame returns busy. A committed
>   frame runs to completion and is never cancelled.
> - **`BlitWait` on a V2 machine** is a compatibility wait for a quiet device: no frame in
>   flight, no commit validating or pending, no upload draining. It is bounded and returns busy
>   where it cannot wait.
> - **Stage 8 is V2 only.** The kernel gets its device layer, the epoch and the waits. The GUI
>   and `vector.c` get V2-library builds, so a V2 machine boots, runs its consoles, the GUI with
>   text and pixel panes, pane programs, and lends, holds and resumes the screen, with no V1
>   compatibility layer. Programs that open a LIBGFX hardware session (the Lisp device's GFX
>   family, `copblit.c` and its users, the games and examples) and the GUI's scene panes stay
>   V1-library work until a V2 build or a V2 scene interface exists. The V1 library's port
>   continues separately.

## Review disposition

The independent review of 2026-12-11
(`.superpowers/sdd/2026-12-10-graphics-v2-impl/v2-library-design-review.md`) found one critical
item, five important items and 17 minor items. Each was checked against the code of
`system/libgfx/v2_*.c` and `kernel/graphics_lend*`.

| Item | Disposition |
| --- | --- |
| C1 | Accepted. [Guarded spans](#guarded-spans), ruling V16, `host.c`'s `gfx2_route_current`; the plan's Task 3 `guard_refuses`, Task 5 `upload_guard` and Task 14 `handover_race` |
| I1 | Accepted. [How the library waits](#how-the-library-waits), ruling V15, plan ruling N5 |
| I2 | Accepted. The hold and the return publish the lender's bind frame; plan Task 13 `hold_mode_change` |
| I3 | Accepted, the strong form: palette entry 0 of both palettes, the scene pair filled and flipped, and also the region table reset and the glyph plane off, which the review did not name. Ruling V9 |
| I4 | Accepted, with a different mechanism. The `rev` and the hash are replaced by a RAM shadow of the owner part (ruling V13), which needs no rule about touches and cannot collide. The walk is bounded at 16,384 nodes |
| I5 | Accepted, option (b): no lessee under `LIBG2` (ruling V14). The V1-only list is widened from a grep of the tree, and `no_v1_layer` is scoped to the system's own paths, with the list checked against the grep |
| M1, M2 | Accepted. The seam has seven names: the review's six and `gfx_timeout_frames`, which `v2_fence.o` also calls |
| M3 | Accepted in part. `g2_open` refuses a task that already owns graphics. The shared sentinel symbol is rejected: LIBGFX would have to export it, and §9 freezes LIBGFX and the V2 stream edits none of its files. A program that calls `g2_open` first and then `gfx_open` is not stopped by `LIBG2`. ADR §10's "never both" remains a rule for programs, and Task 2's `both_libraries` test pins the order that `LIBG2` can catch |
| M4 | Accepted. Plan ruling N13 |
| M5 | Accepted. No bus-write counter is added. `incremental` uses `bank_words` of `g2_frame_status`, checked against the working set as MCP `gfx_timeline` (`"set": "working"`) or a saved snapshot shows it |
| M6 to M10 | Accepted. [Which calls test](#holds-and-the-epoch); the atlas copy per submit; the device text; ruling V5; ADR §11 |
| M11, M12 | Accepted. The plan's Task 15A lists every GUI file that calls `gfx_`, and Task 15B adds the HolyC32 mirror of `Cons32G2Cmd` (`I16` and `U8` fields, the same 40-byte layout, checked by a test). Tasks 7 and 15 are split into 7A and 7B, and 15A and 15B |
| M13 | Accepted. The test kernel's `GraphicsAcquire` caller hook is in Task 17's Files. The `BlitWait` -6 behaviour is in the kernel section |
| M14 to M17 | Accepted. A lender waits for its events; `g2_close` with interrupts off returns BUSY; the open gap is accepted and documented; D1 to D4 are asked before Task 2 |

No minor was rejected outright. M3's sentinel is the only part rejected, and I4's `rev` and
hash are replaced by the shadow. One new owner question follows from I3. The resume now turns
the glyph plane off and resets the region table, as a borrow does, so a resumed `LIBG2` program
gets its glyph plane back from `g2_restore` but must send its regions again. This is
consistent with LOST, but it is a change from V1, whose resume restored them from the save.
That rule (a resume resets the region table and turns the glyph plane off) was accepted by the
owner 2026-12-12.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
