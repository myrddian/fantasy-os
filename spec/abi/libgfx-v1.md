<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBGFX guest ABI v1

LIBGFX provides indexed raster drawing and presentation to CONS-32 guest programs on native
v5.0. Link `build/libgfx.o` explicitly on the host or `/SYS/LIB/LIBGFX.O` in the guest. C and
HolyC32 include `<cons32_gfx.h>` and use the [guest device ABI](guest-device-v1.md).
The library has its own static session per linked program instance. The owner task establishes
and uses the session while its code and storage remain loaded. The graphics claim stays with
the kernel task until it exits. Calls through exported shims or from sibling tasks fall
outside the owner instance contract.
On a [pixel console](kernel-v6.md#pixel-consoles), `gfx_open` opens a pane session on the
console's surface instead, which [LIBGFX v2](libgfx-v2.md) specifies; the sections below cover
every other session.

## Session and drawing

`gfx_open` uses buffered 1024 × 768 as its default. Explicit modes select either raster in
buffered or direct mode. The text overlay flag is available with the 640 × 480 modes.
Open requires an enabled interrupt flag so the cooperative kernel claim may run. It snapshots
the mode and working presentation controls, issues GRAPHICS_RELEASE, waits for a blank with the
release latched, drains the inherited Blitter, sets the new raster and waits for the new routing.
`gfx_close` releases the working Copper selectors and cancels pending flips in its first
batch. It restores the saved working controls, waits for a subsequent blank and retires the
session's scratch handles after admitted transfers drain. Raster and palette storage follow
the existing hardware persistence rules.

`gfx_present` returns the selected raster's accepted flip count in buffered mode or the new
FRAME count in direct mode. `gfx_wait_frame` waits for the next observed FRAME count. Each
accepts an optional four-byte output. A changed route, canceled pending flip or unexpected
publication epoch reports CONFLICT. A buffered page becomes draw storage again after its
next exchange and retains its previous contents. Close cancels publications that are still
pending when GRAPHICS_RELEASE reaches the device.

Use signed coordinates from −32768 to 32767, widths at most 1024 and heights at most 768.
`gfx_clip` intersects the half-open clip rectangle with the selected raster. A wholly
clipped draw succeeds with no writes. Lines include both endpoints and draw the pixels of the
[peripherals v11 line](../devices/mmio-v11.md#line): on each step of the major axis the pixel
nearest the ideal line, with exact halves toward +x and +y, so the endpoint order never changes
the pixels. See [Blitter v2](#blitter-v2) for when the Blitter draws them. Outline rectangles draw their original
perimeter with a single visit to shared corners. CPU spans write precisely their clipped
lanes with aligned words where possible. Buffered fills of at least 128 pixels use the
Blitter. Palette calls use indices 0–255 and RGB24 working values.

## Scratch, blitting and text

Bitmap dimensions are positive and obey the raster size limits. The allocator rounds stride
to a four-byte boundary and finds the first available extent in 192 KiB of scratch. It
reserves the first 64 KiB for two lazy font atlases. The session's first
[queue](#blitter-v2) takes a 12 KiB extent and one handle slot from the same allocator and keeps
them until close. Each positive handle fits a Lisp fixnum
and carries a generation that advances across reopen. The reserved handle zero names the
current raster. Free reports BUSY while the Blitter holds scratch potentially in use.
Upload borrows an input RAM byte buffer with explicitly supplied length and stride and
validates the complete source footprint before admitting work. Each progress step borrows
only a contiguous part of one retained row.

A blit request is an aligned 36-byte input record of nine guest words.

| Word | Width and meaning |
| --- | --- |
| 0 | Unsigned source surface handle |
| 1 | Unsigned destination surface handle |
| 2, 3 | Signed source x and y |
| 4, 5 | Signed destination x and y |
| 6, 7 | Unsigned width and height |
| 8 | Unsigned colour key for keyed copies |

The library intersects source and destination bounds in matched coordinates, applying the
session clip to a raster destination. Hardware copies use resolved buffered or raw
operands. Direct raster transfers use bounded scalar steps. A copy within one surface
uses pre-copy values in either overlap direction. Keyed copies preserve destination
pixels for pixels matching the key.

Text accepts at most 128 font index bytes, a foreground index and either a background
index or CONS32_GFX_TRANSPARENT. It fills the clipped background once for opaque text,
expands missing glyphs from Font RAM in small batches and uses keyed copies from the
selected atlas. The atlas for foreground index 0 uses 255 as its internal key. Two slots
retain the two last-used colours with deterministic eviction. Call `gfx_font_reload`
after modifying the font.

## Scene and Copper

In 640 × 480, `CONS32_GFX_HIDDEN` opens with the opaque text mode still visible.
`gfx_reveal()` changes that session to graphics-only once its initial page is ready.
Use either the hidden flag or the text overlay flag.

`gfx_tile_upload(first, bytes, length)` transfers complete 32-byte tiles, starting at
tile index `first`. `gfx_map_upload(layer, first, entries, length)` takes a byte
length in whole little-endian halfwords. The aligned buffer starts at entry `first`
of one 32 KiB map. Transfers validate the full span before writing. Palette setters
accept RGB24 and the scene getter returns the working entry. Scene palette changes
reach composition at vertical blank.

The scene size, background, sprite and composition calls encode the [v4 registers and
descriptors](../devices/mmio-v4.md). The background record takes the packed control
word, unsigned 16-bit scroll coordinates, an affine matrix and two signed 16.16
references. The sprite record takes signed 16-bit position and pivot coordinates,
a tile index and size in tiles, flags, priority and palette bank. An affine sprite
also carries a matrix and signed box offset and size in pixels. Plain sprites ignore
the matrix and box. `gfx_sprites_disable` clears the enabled range's control words.
Composition takes packed control, signed origin, a half-open clip and the raster
key. Invalid descriptors leave the working registers or descriptor unchanged.

`gfx_scene_submit` requires an idle renderer and stores the expected publication
counter in its aligned output when it admits a scene. `gfx_scene_poll` returns
PENDING while the scene is in flight, and `gfx_scene_wait` waits for its publication.
A mismatched or retired counter, or a changed raster epoch, returns CONFLICT.
Only the last admitted scene has a fence. The helpers serialize scene writes with
submission and return BUSY when the renderer or Blitter is already occupied. A caller
can issue a raster flip while the scene is pending to display both on the same blank
if the scene becomes ready by that blank. Their completion conditions are independent.

The Copper builder has one guest-memory draft per session. `gfx_copper_begin` selects
a domain and resets the draft. `gfx_copper_move` validates the ordering, capacity and
[v5 target rules](../devices/mmio-v5.md#copper-lists). A rejected append leaves the
previously valid draft available. `gfx_copper_commit` writes a complete valid list with
END into an available bank before changing the selector. For the scene domain the
selector takes effect at the next accepted SUBMIT and the output pointer must be
null. Display commit waits for a blank and matches the effective selector, optionally
returning that frame in an aligned output. `gfx_copper_disable` clears the working
selector and uses the same domain-specific latch behavior. Empty lists are valid.

The progress API also supports `gfx_copper_commit_begin()` and
`gfx_copper_off_begin(domain)`. They reserve the ordinary progress slot.
Each commit step writes at most one guarded batch before final selector
admission. A display step waits for the accepted selection to latch and
returns the observed frame. The scene domain completes at selection and
returns zero. [Lisp guest devices](lisp-devices-v1.md)

`gfx_sin` and `gfx_cos` take signed 16.16 turns and return signed 16.16 samples in
steps of 1/1024 turn, choosing the lower phase and rounding the sample to nearest with
ties to even. `gfx_fixed_mul` and `gfx_matrix_mul` use exact two-word intermediates
and round down to signed 16.16. Matrix multiplication sums each pair of full products
before rounding. Overflow returns INVALID and preserves the output. `gfx_sprite_box`
takes source dimensions in pixels and signed 16-bit pivot coordinates. It computes
the existing padded, clipped sprite-sampling box, including a 1 × 1 box for a singular
matrix.

`gfx_buffered_bands` draws up to 64 ordered bands on the draw page. Each aligned
record contains left and right edge positions and their increments per output row
in signed 24.8 pixels, starting y, height in rows and palette index. Edge positions
and their value after the last row must fit ±32,768 pixels. Steps must fit
±8,192 pixels per row. The half-open span covers pixel centers in each row.
The call validates the complete input before drawing and clips each row to the
current raster clip. Empty and clipped-away rows have no effect. It borrows the
records only during the call and admits one Blitter command at a time.
Synchronous scalar fills guard each batch of at most 32 aligned words or 32 byte
stores, while `gfx_step` keeps its smaller progress quantum.

## Glyph plane

The glyph plane of [peripherals v10](../devices/mmio-v10.md) draws a grid of cells over the
1024 × 768 raster ([ADR 0030](../../docs/adr/0030-glyph-plane.md)). The calls are plain C over
its registers, its 128 × 96 map and its 32 KiB of glyph RAM. Each requires an open session in
`CONS32_GFX_BUFFERED_1024` or `CONS32_GFX_DIRECT_1024` and returns `CONS32_DEVICE_INVALID`
without a session, in a 640 mode, while the session closes and for any argument outside the
ranges below. A rejected call writes nothing. Neither memory is a Blitter operand, so the calls
also work while a LIBGFX operation is admitted.

| Call | Effect |
| --- | --- |
| `gfx_glyphs(const Cons32GfxGlyphs *config)` | Writes GLYPH_FONT, GLYPH_ORIGIN and GLYPH_CONTROL from an aligned five-word record |
| `gfx_glyph_cells(x, y, const uint32_t *cells, count)` | Copies `count` cells into map row `y` from column `x` |
| `gfx_glyph_load(first, const uint8_t *bits, bytes)` | Copies `bytes` bytes of glyph rows into glyph RAM from glyph `first` |
| `gfx_glyph_cell(glyph, fg, bg, transparent)` | Returns a packed cell word |

**`Cons32GfxGlyphs`** holds `enabled` (0 or 1), `cell` (0 for 8 × 16, 1 for 8 × 8, 2 for 16 × 16,
also named `CONS32_GFX_GLYPH_8X16`, `_8X8` and `_16X16`), `font` (0 to 4,095 glyphs) and signed
`origin_x` and `origin_y` (−32768 to 32767). Like every glyph register, the values take effect at
the next vertical blank.

**Cells.** `x` is 0 to 127, `y` is 0 to 95 and `x + count` is at most 128, so a run never leaves
its row. `cells` is an aligned RAM buffer of `count` words; a count of 0 writes nothing. The copy
uses checked 32-word native moves, the block path of
[ADR 0029](../../docs/adr/0029-fast-block-operations.md). The library does not inspect the words:
callers keep reserved bits 31:29 zero, as `gfx_glyph_cell` does.

**`gfx_glyph_cell`** packs `glyph & FFF`, `fg & FF` in bits 19:12, `bg & FF` in bits 27:20 and bit
28 when `transparent` is nonzero.

**Glyph RAM.** `first` counts glyphs of the cell size that GLYPH_CONTROL holds, 16, 8 or 32 bytes
each, as GLYPH_FONT does. `first × size + bytes` is at most 32,768, so a load never wraps, and
`bits` is a RAM buffer of `bytes` bytes at any alignment. Set the cell size with `gfx_glyphs`
before loading glyphs for it.

**Sessions.** `gfx_open` and `gfx_close` write 0 to GLYPH_CONTROL, so a session starts and ends
with the plane disabled. The map and glyph RAM keep their contents. When a graphics owner ends
without closing, the [kernel v6](kernel-v6.md#graphics-task-end) disables the plane.

## Blitter bands and BlitWait

LIBGFX splits every Blitter copy, keyed copy and fill it issues into bands of whole rows. Each
band's BLIT_EDGES, `32 + 8 × H + 2 × T` by [peripherals v5](../devices/mmio-v5.md#admission-and-timing),
is at most 32,768 edges, about 2 ms, which bounds the interrupt delay that a CPU access waiting on
a Blitter lock can cause ([ADR 0030 §6](../../docs/adr/0030-glyph-plane.md#6-blitter-signalling)).
The band height assumes `ceil((1 + W) / 2)` transfers per operand and row, so a full-width copy
band is 15 rows and a full-width fill band 31 rows. A copy within one surface whose destination
lies below its source runs its bands from the bottom up, so the result keeps pre-copy values.
After a banded LIBGFX operation, BLIT_EDGES shows only the last band that was admitted.
In the step interface each band is one step that admits one command, and a cancelled operation
ends after its admitted band. The synchronous calls sleep in `BlitWait` between bands and while
the Blitter is busy, instead of yielding in a loop.

## Blitter v2

The Blitter v2 calls of [ADR 0031 §7](../../docs/adr/0031-blitter-v2.md#7-software) are plain C
over the [peripherals v11](../devices/mmio-v11.md) registers. Each needs an open session that is
idle, as the drawing calls do, and returns `CONS32_DEVICE_INVALID` for an argument outside the
ranges below, writing nothing.

| Call | Effect |
| --- | --- |
| `gfx_blit_mode(logic)` | Sets the session's logic mode: `CONS32_GFX_REPLACE`, `_XOR`, `_AND` or `_OR` (0–3) |
| `gfx_expand(x, y, handle, w, h, fg, bg)` | Draws `w × h` pixels of the 1-bit bitmap `handle` at `(x, y)` on the raster |
| `gfx_queue_begin()` | Starts an empty queue |
| `gfx_queue_add(const Cons32GfxBlit *blit, op)` | Adds an entry to it |
| `gfx_queue_submit(flags)` | Starts the queue, at once or with `CONS32_GFX_AT_VBLANK` at the next vertical blank |
| `gfx_region_set(index, const Cons32GfxRegion *r)` | Writes raster region `index`, 0–15 |

**Logic modes.** Open sets replace. The mode applies to every pixel a drawing call writes, on
every path, so a call's result never depends on which path draws it. The Blitter applies it to
copies, keyed copies, fills, text, lines, expands and queued entries. Where the CPU draws instead,
in direct sessions, for outline rectangles and for lines and expands the Blitter cannot take, it
reads each destination byte and writes it back through the same function. Uploads, and the
library's own glyph atlas, always store their bytes. In a buffered session every fill,
`gfx_pixel`, `gfx_hline` and `gfx_vline` goes to the Blitter while the mode is not replace,
whatever its size. XOR therefore rubber-bands on any path: a line or rectangle drawn twice in XOR
leaves the raster as it was.

**Bands in a logic mode.** A mode other than replace reads each destination transfer before it
writes it, so the [band rule](#blitter-bands-and-blitwait) counts the destination twice: a
full-width copy band is 10 rows and a full-width fill band 15. Every command, queued or not,
stays within 32,768 edges.

**Lines.** `gfx_line` uses START 5 in a `CONS32_GFX_BUFFERED_1024` session whose clip is the
whole page, when the longer axis spans at most 29,663 pixels, so that the line's BLIT_EDGES,
at most `32 + 29,664 + 3 × 1,024`, stays within a band. It is then one admitted command in the
step interface. Otherwise the CPU steps the same rule in batches of 16 points, in the session's
logic mode, so every path writes the same bytes.

**Expand.** The bitmap holds 1-bit rows: bit 7 of each byte is the leftmost pixel, and a row of
`w` pixels takes `ceil(w / 8)` bytes, which must fit the bitmap's width, with `h` at most its
height. Upload it with `gfx_bitmap_upload` like any bitmap. Set bits draw `fg`, clear bits draw
`bg`, and `bg = CONS32_GFX_TRANSPARENT` leaves them unchanged. The pixels are clipped to the
session clip. A buffered session uses START 4 in bands, unless the clip cuts the left edge at a
column that is not a multiple of 8 from `x` and is not the page's own left edge, which the
Blitter cannot express; the CPU then draws, as it does in direct sessions.

**The queue.** `gfx_queue_begin` reserves the descriptor area on the session's first call,
returning `CONS32_DEVICE_NO_SPACE` when bitmaps fill scratch, waits for any queue still running,
because the descriptor area is shared, and opens a queue of at most `CONS32_GFX_QUEUE_LIMIT` (256) descriptors. Each
`gfx_queue_add` clips its entry and splits it into bands as the synchronous calls do, so one call
may take several descriptors; it returns `CONS32_DEVICE_NO_SPACE`, adding nothing, when they do
not all fit. The entry's logic mode is the session's mode when it is added. `op` is the START
value, and the `Cons32GfxBlit` words mean:

| `op` | Entry |
| --- | --- |
| `CONS32_GFX_QUEUE_COPY` (1) | A copy, as `gfx_blit` |
| `CONS32_GFX_QUEUE_FILL` (2) | A fill of the destination rectangle in colour `key`; the source words are ignored |
| `CONS32_GFX_QUEUE_KEY` (3) | A keyed copy, as `gfx_blit_key` |
| `CONS32_GFX_QUEUE_EXPAND` (4) | An expand of bitmap `source` onto the raster at the destination point, with `fg` in `key` bits 7:0, `bg` in bits 15:8 and bit 16 for a transparent background. The source point must be (0, 0) |
| `CONS32_GFX_QUEUE_LINE` (5) | A line on the raster from the destination point to the source point in colour `key` |

Each queued command's BLIT_EDGES includes the 48 edges of its descriptor fetch, during which it
holds no lock, so a queued line or band shows 48 more than the same START would; the 32,768-edge
bound applies to the operation alone.

An entry that names the raster needs a buffered session. A queued line needs the conditions
under which `gfx_line` uses the Blitter, and a queued expand one the Blitter can express;
otherwise the call returns `CONS32_DEVICE_INVALID`. `gfx_queue_submit` ends the chain and, once
the Blitter and renderer are idle, writes BLIT_QUEUE_CONTROL and BLIT_QUEUE. It returns when the
queue is accepted and does not wait for it. The queue holds BLIT_STATUS BUSY until its end, so
`BlitWait` returns at the end of the whole queue, and every LIBGFX call that would touch the
raster or the Blitter waits for it first. A queue started with `CONS32_GFX_AT_VBLANK` runs after
that blank's flip, so it draws into the page the flip has freed. LIBGFX starts no scene while such
a queue waits: `gfx_scene_submit` returns `CONS32_DEVICE_BUSY` while BLIT_STATUS BUSY is set,
which includes a waiting queue. A program that drives the renderer's registers itself must not
start it while a queue waits: if the renderer is busy when the queue admits its first entry, that
entry is refused and the queue stops, which BLIT_QUEUE_STATUS shows. An empty queue submits
nothing. `gfx_close`, and the kernel's task-end restore, cancel a queue that waits or runs.

LIBGFX starts queues with a direct CPU write. A private build can benchmark guarded sequencer
admission for an immediate buffered-raster-only queue on a sequencer-aware kernel. Both paths
return after admission and leave completion visible through Blitter status. The trial holds the scratch
claim while the queue runs and closes the private channel when the library next observes idle,
before reusing the descriptors, or on close. Older kernels, vblank starts and queues using other
surfaces take the direct path. If the guarded kick cannot start, LIBGFX checks that STOP left
the kick unissued before making a direct attempt. A possibly accepted kick is never repeated.
`gfx_present` requests the hardware raster flip directly and waits for its existing fence.
The [prepared display API](#prepared-graphics-jobs) publishes a complete display bank on a
chosen blank. The ordinary display setters write working state directly.

**Regions.** `Cons32GfxRegion` is an aligned record of eight words, `x`, `y`, `w`, `h`,
`source_x`, `source_y`, `scroll_x` and `scroll_y`, each 0–65,535. The call writes ORIGIN, SIZE,
SOURCE and SCROLL of region `index`, which take effect at the next vertical blank. A width or
height of 0 disables the region. The region table is no Blitter operand, so the call also works
while an operation is admitted. `gfx_open` and `gfx_close` reset the table: region 0 the
1024 × 768 identity, regions 1–15 disabled.

**Display-list helpers.** `cons32_copper_blitter.h` names the display Copper targets
`CONS32_COPPER_GLYPH_CONTROL`, `_GLYPH_FONT`, `_GLYPH_ORIGIN` and `CONS32_COPPER_REGION(i, j)`,
which `gfx_copper_move` accepts in the display domain under their v11 value rules.

## Prepared graphics jobs

These optional calls require a full hardware graphics session and discover the prepared-job
shims from [kernel v7](kernel-v7.md). If either the machine or kernel lacks support,
the preparation and capture calls return `CONS32_DEVICE_FAULT_UNAVAILABLE`. A session
can own one prepared job at a time. Preparation copies the input into a kernel-owned
allocation and reserves a sequencer channel. The caller can immediately change or free
the input. Only `gfx_prepared_start(job)` starts device work. A successful start is
one-shot. The display capture and both start paths require current scene ownership.
`SceneLease` returns busy while a started job can still write to the scene. Wait for
the job to finish or close it and retry once it has drained. An unstarted reservation
can be kept across a lease and started once scene authority returns. A full graphics
handoff can revoke a started job under the ordinary kernel rules. Close the local
handle to release the library slot after a revocation.

`gfx_tile_upload_prepare(first, bytes, length, out)` prepares an upload to the same
tile RAM as `gfx_tile_upload`. The source must be word-aligned and the length must be a
positive multiple of 32 bytes, with the range inside the 8,192 tiles. Start requires
a stable route and an idle renderer and Blitter. A busy start leaves the job staged
so the owner can retry. After launch, ordinary tile writes and scene submission
report busy until the owner closes the job. The owner can prepare other scene settings
while the transfer runs. Hardware can still refuse a transfer if a
live lock conflicts. The terminal status reports how many words were written before
the refusal. Wait for the lock to clear and restart with a fresh prepared job for the
complete idempotent range or the remaining whole tiles, including any partial tile.
Submit a scene using the new tiles after the copy completes and the job is closed.

`gfx_display_capture(bank)` reads the current working settings into a 1,312-byte
`Cons32GfxDisplayBank`. The first eight words are the presentation control, origin,
clip origin, clip size and key, followed by glyph control, font and origin. Each of
the next sixteen region rows is the packed origin, size, source and scroll. The last
256 words are the scene palette, each a 24-bit RGB value. The fields use the ordinary
[device encodings](../devices/mmio-v12.md#vertical-blank-publication).

`gfx_display_prepare(bank, target_frame, out)` makes a copy of this entire bank for
the blank where `CONS32_VIDEO_FRAME` becomes `target_frame`. Use a frame in the
forward 32-bit half-range. Start with a stable route and a future target. A target
already reached at start returns `CONS32_DEVICE_REFUSED` and leaves the job staged.
After launch, the existing composition, glyph configuration, region and scene
palette setters report busy until close. Once the hardware has staged and armed
the bank by the edge before the target blank, it publishes all the settings together
at that blank. A missed arm, failed stage or cancellation before publication contributes
zero staged values. The display Copper can still apply its scanline changes. Publish
uses normal bus grants, so allow lead according to the workload and check the result.

`gfx_prepared_status(job, out)` returns OK with a snapshot. `gfx_prepared_wait(job,
timeout_ms, out)` returns OK with a terminal snapshot or PENDING with a nonterminal
snapshot. Wait on a staged job returns PENDING immediately. Timeout accepts zero
for a poll, 1 through `0x7fffffff` milliseconds, or `0xffffffff` for an indefinite
wait. The record holds state, committed COPY words, hardware error, error address
and a 0/1 publication flag. State ranges from `CONS32_GFX_PREPARED_STAGED` through
running, armed, done, cancelled and error. Check DONE for a completed copy and both
DONE and `published` for a completed display publication. The publication flag can
be set before the final END completes. `gfx_prepared_close(job)` cancels outstanding
work and revokes the handle. It preserves completed writes and publications.
`gfx_close` and task exit cancel outstanding jobs and release their resources.
[Runnable use cases](../../examples/graphics/README.md)

## Progress and damage

Long operations have synchronous calls and corresponding `*_begin` calls. A begin
returns PENDING when it admits one operation. While admitted, other calls report BUSY
unless the operation supports cancellation or close. An aligned `Cons32GfxProgress`
output contains three consecutive words.

| Word | Meaning |
| --- | --- |
| 0 | Wait hint for immediate work, frame change, Blitter retirement or renderer progress |
| 1 | Byte offset of the input slice requested for the next step |
| 2 | Exact size of the input slice requested for the next step |

`gfx_step` takes that RAM slice or a zero-byte slice when the operation requests no
input. The optional aligned result is written only on completion. An invalid slice
leaves the operation pending at its current offset. The library keeps scalar work
progress between calls. It borrows input only within the current step. Each step
touches at most 32 CPU pixels or input bytes per transfer batch, or submits a single
Blitter command. A line batch advances at most 16 Bresenham points. Hardware completions and frame waits leave the task free to yield.
The v5.0 synchronous wrapper yields between waits when interrupts are enabled.
On the v5.1 profile it uses the kernel's `WaitFrame()` for frame hints and, from
[kernel v6](kernel-v6.md), `BlitWait()` for Blitter hints. The step interface
still returns hints to its caller, so a logical Lisp worker can wait without blocking the world.
Cancel can
discard unissued work immediately. An admitted blit or flip completes under its adopted
epoch before cancellation retires. Close can cancel a still-pending flip.

`gfx_damage_add` names a logical change by an aligned four-word rectangle record
containing signed x and y, width and height. It records the change on each physical page
in buffered mode and on the one raster in direct mode. Each list holds up to 32 rectangles.
Intersecting rectangles merge and a full list collapses to its covering rectangle.
`gfx_damage_read` returns the current draw page's rectangles as consecutive four-word
records, plus an aligned count and generation. Use separate storage for each output.
Insufficient capacity reports NO_SPACE and preserves all outputs. A subsequent change
or successful flip invalidates an outstanding acknowledgement. `gfx_damage_ack`
rechecks the epoch and retires only the enumerated draw page's damage.

## Verification

`make test-libgfx` exercises the packaged C library on the guest kernel through MCP.
The fixture checks paired clipping, line octants, both copy directions, a two-page
damage cycle, Blitter and flip cancellation, checked buffers, scratch and atlas reuse,
scene publication and Copper latch boundaries, malformed drafts and affine arithmetic,
and masked-batch edge measurements. In the v5.0 kernel fixture, sampled scalar fill,
line, copy, upload and atlas expansion calls take 3559, 8969, 9905, 4123 and 8334
guest edges respectively. These samples include guest call overhead.
The same target runs `tests/integration/graphics/glyphs.c`, which checks the glyph calls and their
rejections, banded fills and overlapping full-page copies, `BlitWait` after an admitted band and
the timer advancing during a full-page copy, then reads the cells through MCP `glyph_read` before
and after the kernel's task-end restore. Its `tests/integration/graphics/queue.c` checks the
Blitter v2 calls: logic modes over a full-page XOR fill, expand on both paths, lines that tie,
regions, a full queue, and a vertical-blank queue of 50 icon copies and 20 lines that it waits
for with `BlitWait`, then leaves samples of those pixels in glyph map row 10 for MCP `glyph_read`.
`make test-libgfx-video` links a HolyC32 caller to the same library, compares the full
monitor and SDL frames and checks five literal pixels after publication at blank 100.
`make test-gfx-demos` compares the direct kernel guest to the raw indexed desktop
at matching animation phase and compares both installed guests' monitor and SDL captures.


## Profiled transfers

`build/libgfx-v5.1.o` is the v5.1 build of the same library. Scene and scratch uploads use
checked 32-unit native moves after the same readiness and routing checks. Unaligned input
uses byte moves. A nonzero residual reports `CONS32_DEVICE_REFUSED`. The accepted prefix
may already be present. Checked scalar palette and flip accesses use the current bus reply.
Read outputs change only on success. The library leaves the sticky refusal record available
to the program.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
