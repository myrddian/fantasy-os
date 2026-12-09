<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBGFX guest ABI v2

LIBGFX v2 adds the pane backend of [ADR 0028 §2](../../docs/adr/0028-gui-session-support.md#2-pixel-consoles)
to [LIBGFX v1](libgfx-v1.md). A program whose console is a
[pixel console](kernel-v6.md#pixel-consoles) draws into that console's surface through the
ordinary LIBGFX calls, and the GUI shows the surface in a pane. Everything v1 says still holds for
a session on any other console, and for the calls this page does not name. The library, its
header `<cons32_gfx.h>` and its exports are unchanged except for two additions:
`CONS32_GFX_REFUSED` and [`gfx_raster_copy`](#copying-ram-to-the-raster).
[LIBGFX v1](libgfx-v1.md) · [Kernel v6 pixel consoles](kernel-v6.md#pixel-consoles) ·
[Rectangle operations](../isa/native-v6.md#rectangle-operations)

## Opening a pane session

`gfx_open` and `gfx_open_begin` first validate their arguments as v1 does and give
`CONS32_DEVICE_INVALID` or `CONS32_DEVICE_BUSY` in the same cases: a bad mode or flags, a session
already open, or interrupts off. A caller that holds the [scene lease](kernel-v6.md#the-scene-lease)
opens a [scene session](#scene-sessions) instead, whatever its console. Otherwise they ask the
kernel whether the caller's console is a pixel console, with `ConSurface(0, …)`
([id 0](kernel-v6.md#pixel-consoles)).

- **On a pixel console**, `CONS32_GFX_DEFAULT` with no flags opens a **pane session** and returns
  `CONS32_DEVICE_OK` at once; `gfx_open_begin` returns OK too, not PENDING. Every other mode
  returns `CONS32_GFX_REFUSED` and opens nothing: the hardware modes belong to full-screen
  programs. `CONS32_GFX_DEFAULT` with a flag stays `CONS32_DEVICE_INVALID`, as in v1.
- **On a text console**, every mode opens the v1 hardware session, unchanged.

A pane session takes no graphics claim and writes no graphics register, raster page, scratch or
Blitter register, so it runs beside the graphics owner, the GUI. Its raster, the surface handle
`CONS32_GFX_RASTER`, is the surface: `w × h` bytes, one palette index each, row-major with a
stride of `w`. Open sets the clip to the whole surface, the logic mode to replace and the damage
list to the whole surface, as for a direct session. The session belongs to the task that opened
it, as v1's does.

## Drawing

The drawing calls keep v1's arguments, validation and clipping, and draw on the CPU into the
surface before they return. Every one applies the session's [logic mode](libgfx-v1.md#blitter-v2)
to every byte it writes, reading the old byte and writing back the function of the two, so a
call writes the same bytes as on the hardware paths. In replace, the block paths below store
their bytes directly.

| Call | In a pane session |
| --- | --- |
| `gfx_clip` | Intersects the clip with the surface |
| `gfx_fill`, `gfx_pixel`, `gfx_hline`, `gfx_vline` | One `FILLR` of the clipped box through `cons32_block.h` in replace; otherwise a read-modify-write of each row, a word at a time with the mode chosen once per row |
| `gfx_rect` | The original perimeter, each pixel once |
| `gfx_line` | The v1 CPU stepper, so the pixels follow the [v11 tie rule](../devices/mmio-v11.md#line) as on every path |
| `gfx_text`, `gfx_text_begin` | The hardware paths' result: the background where a glyph is clear, unless it is `CONS32_GFX_TRANSPARENT`, then the foreground on its set bits, each through the logic mode. See [pane text](#pane-text) |
| `gfx_expand` | The v1 CPU expand, since a pane has no Blitter |
| `gfx_blit`, `gfx_blit_key` | One `MOVER` or `MOVEK` of the clipped box through `cons32_block.h` in replace. A copy within one surface whose boxes overlap, such as a scroll, is split into operations whose rectangles do not meet, which `MOVER` requires: bands of `|dy|` rows, from the bottom when it moves down, or when only x moves, columns of `|dx|`, from the right when it moves right. The result keeps pre-copy values. A copy in another logic mode goes pixel by pixel in the same order rule |
| `gfx_blit_mode` | Sets the logic mode for every drawing call above |

**Bitmaps.** `gfx_bitmap_alloc` takes each bitmap from the program's C library heap with `malloc`,
never from graphics scratch, which belongs to the graphics owner. The handles, their 32 slots,
their generations, the four-byte stride rule and the size limits are v1's. A full heap gives
`CONS32_DEVICE_NO_SPACE`. `gfx_bitmap_free` frees the block at once, and `gfx_close` frees every
bitmap the session still holds. `gfx_bitmap_upload` and its step form work as in v1.

**The step interface.** `gfx_fill_begin`, `gfx_rect_begin`, `gfx_line_begin`, `gfx_blit_begin`,
`gfx_open_begin`, `gfx_close_begin`, `gfx_present_begin` and `gfx_wait_frame_begin` finish their
work before they return, and return `CONS32_DEVICE_OK` instead of PENDING, so a caller that runs
the steps only after PENDING needs no change. `gfx_bitmap_upload_begin` admits an upload whose
steps run as in v1. `gfx_text_begin` returns PENDING and asks for one glyph a step, at offset
`index` with length 1, as v1 does; each `gfx_step` draws that glyph. `gfx_text` draws every glyph
in one call.

## Pane text

Text needs no graphics scratch. A pane keeps two glyph atlases in the program's heap, 32 KiB each,
for the two colour pairs it used last, as v1's two scratch atlases do. A glyph is expanded from
Font RAM into the atlas of its pair on its first use, 8 × 16 bytes. In replace each glyph is then
one `MOVER` of its clipped part from the atlas, or for transparent text one `MOVEK` whose key is
a byte the atlas holds in the clear pixels, `(fg + 1) & FF`. In a logic mode, or when the heap
has no room for an atlas, each Font RAM row is spread into word masks through a 256-entry table
and written into the words it meets, a read-modify-write under the mask. `gfx_font_reload` and
`gfx_close` free the atlases, so call `gfx_font_reload` after changing the font, as in v1. The
box a text call may draw is marked for the next present when the call begins.

## Raster text

`gfx_text` and `gfx_text_begin` in a hardware session draw with the Blitter v2
[expand](../devices/mmio-v11.md#expand) operation (START 4) instead of v1's colour atlases. The
pixels are v1's: the foreground on a glyph's set bits and the background, or nothing for
`CONS32_GFX_TRANSPARENT`, on its clear bits, each through the session's
[logic mode](libgfx-v1.md#blitter-v2).

- **Font rows.** The first 4 KiB of graphics scratch hold a 1-bit copy of the font, 16 bytes a
  glyph at `16 × glyph`. A glyph's rows are copied from Font RAM, four word stores, on its first
  use in the session, after the Blitter is idle, since the Blitter refuses CPU writes to a source
  it is reading. The copy serves every colour, so call `gfx_font_reload` after changing the font,
  as in v1; until then a changed glyph keeps its copied rows in every colour.
- **One expand a glyph.** An 8 × 16 glyph is one expand from its rows, stride 1, onto the raster:
  320 Blitter edges at an even column in replace, against 416 for v1's key copy from an atlas. In
  replace, opaque text draws its background in the same expand. In a logic mode, opaque text
  first fills its clipped box with the background, as v1 does, and then expands every glyph
  transparently, so a set pixel goes through the mode twice and the result matches v1.
- **The whole string as one queue.** When the session clip keeps every pixel of the string,
  `gfx_text` writes a [descriptor queue](../devices/mmio-v11.md#queue) of the background's fill
  bands and one expand a glyph into the next 8 KiB of scratch, starts it once and sleeps in
  `BlitWait` until it ends. The CPU writes 12 words a glyph instead of starting each expand. If an
  entry is refused, which only a renderer started outside LIBGFX can cause, the call finishes the
  string from the first entry that did not complete, a glyph at a time.
- **A glyph at a time.** A string the clip cuts, and every step of `gfx_text_begin`, start one
  expand a glyph and move on without waiting for it, so the Blitter draws one glyph while the CPU
  prepares the next. The step after the last glyph, and a step after `gfx_cancel`, wait for the
  last expand to retire. A glyph that the clip cuts at the page's left edge is still one expand,
  which the Blitter clips. A glyph that the session clip cuts inside its first byte, and every
  glyph of a direct session, is expanded by the CPU, one row a step.
- **Scratch.** Raster text keeps the first 12 KiB of scratch, the font rows and the queue, so
  bitmaps share the remaining 244 KiB, where v1 reserved 64 KiB for two atlases.

A call returns once every pixel is drawn, as in v1. The step interface is v1's: one glyph a
step at offset `index`, length 1.

## Presenting, waiting and the palette

- **`gfx_present(&fence)`** marks the union of every box the session drew, from the drawing calls
  above and from `gfx_damage_add`, since the last present, with `ConDamage(0, x, y, w, h)`. It
  marks nothing when the session drew nothing. The fence counts the session's presents from 1.
  The GUI takes the damage with `ConDamageTake` and copies that part of the surface to the
  screen. When the console has been freed, the caller is on the system console and present
  returns `CONS32_DEVICE_INVALID`; the drawing still lands in the surface, which the kernel keeps
  until the caller ends.
- **`gfx_wait_frame(&frame)`** sleeps for one frame, `TaskSleep(16)` (*ruling*), and gives the
  hardware's FRAME count after the sleep.
- **`gfx_palette_set`** calls `PaletteSet`. Entries 16 to 255 are shared by every pane. Entries 0 to
  15 are the theme's, and a task without the graphics claim gets `CONS32_GFX_REFUSED` for them.
  `gfx_palette_get` reads the raster palette as in v1.
- **Damage.** `gfx_damage_add`, `gfx_damage_read` and `gfx_damage_ack` keep one list, as in a direct
  session.
- **`gfx_close`** frees the session's bitmaps and ends the session. Drawing since the last present
  is not marked.

## Refused calls

In a pane session these calls return `CONS32_GFX_REFUSED` and touch nothing. Some check their
arguments first, as v1 does, and give `CONS32_DEVICE_INVALID` for a bad one. They drive hardware
that belongs to the graphics owner or to full-screen programs.

| Group | Calls |
| --- | --- |
| Scene engine | `gfx_tile_upload`, `gfx_map_upload`, `gfx_scene_palette_set`, `gfx_scene_palette_get`, `gfx_scene_size`, `gfx_scene_background`, `gfx_scene_sprite`, `gfx_sprites_disable`, `gfx_scene_compose`, `gfx_scene_submit`, `gfx_scene_poll`, `gfx_scene_wait` |
| Copper | `gfx_copper_begin`, `gfx_copper_move`, `gfx_copper_commit`, `gfx_copper_disable`, `gfx_copper_commit_begin`, `gfx_copper_off_begin` |
| Raster hardware | `gfx_buffered_bands`, `gfx_reveal`, `gfx_region_set` |
| Glyph plane | `gfx_glyphs`, `gfx_glyph_cells`, `gfx_glyph_rows`, `gfx_glyph_move`, `gfx_glyph_load` |
| Blitter queue | `gfx_queue_begin`, `gfx_queue_add`, `gfx_queue_submit` |
| RAM to raster | `gfx_raster_copy` |

`gfx_glyph_cell` packs a word and needs no session. The fixed-point helpers need none either.

`CONS32_GFX_REFUSED` is `CONS32_DEVICE_REFUSED`, -33, of the
[guest device ABI](guest-device-v1.md). A pane session reports nothing else under that value.

## Copying RAM to the raster

| Call | Result |
| --- | --- |
| `Cons32DeviceStatus gfx_raster_copy(int32_t x, int32_t y, const uint8_t *source, uint32_t stride, uint32_t width, uint32_t height)` | Copies width × height bytes from RAM at source, rows stride bytes apart, to the raster at (x, y); OK, INVALID, CONFLICT, BUSY, REFUSED |

A hardware session's way to put a RAM image on its raster with `MOVER`
([rectangle operations](../isa/native-v6.md#rectangle-operations)), which the GUI uses to show
a pixel pane's surface (ADR 0028 Amendment 1 §A2, GUI plan G2 ruling R16). The raster is the
draw page of a buffered session, as for every drawing call.

- **Checks.** It needs an open session of the caller's with no operation admitted, as the drawing
  calls do (`CONS32_DEVICE_INVALID` or `CONS32_DEVICE_BUSY`). The rectangle must lie wholly on the
  raster, with x and y not negative, and stride must be at least width and small enough that
  `(height − 1) × stride` does not pass the RAM size; the source's `(height − 1) × stride + width`
  bytes must be in RAM. Otherwise `CONS32_DEVICE_INVALID`, writing nothing. A rectangle with no
  width or no height returns OK at once, touching nothing. There is no clipping and no logic
  mode: the bytes are stored as they are.
- **The route.** The copy goes in bands of whole rows. `MOVER` to the draw page costs about 2.6
  edges a byte and about 21 a row, so a band has `3,840 × 5 / (13 × width + 105)` rows, at least
  one: 4 rows of 320 bytes, 91 of 8, 162 of 1, and one row of 1,024. Each band checks the
  session's route, its raster, mode, buffering, front page and flip count, and that the Blitter
  is idle, with interrupts off and copies in the same span. The check compares the registers
  with a copy of the session's route taken once a call; when they differ the call asks
  `gfx_guard` which status to give. A borrow of the screen, a GRAPHICS_RELEASE or any other
  change of route stops the copy at the next band with `CONS32_DEVICE_CONFLICT`: nothing of that
  band or later ones is written, though earlier bands stay. While the Blitter is busy a band
  waits, or with interrupts off at the call returns `CONS32_DEVICE_BUSY`.
- **The masked span** (measured by the `make test-libgfx` probe, with interrupts off from before
  each call to after it: the most of four copies of two bands of a width less the least of four
  of one band, so the call's own checks drop out and the figure bounds one band and the step
  between two from above). A band of 1 × 162, 3,775 edges; of 8 × 91, 3,199; of 320 × 4, 3,660;
  of 1,024 × 1, 3,272. The call's own cost, a 1 × 1 copy, is 1,519, most of it with interrupts
  on. An interrupt that comes during a band is served at its end, adding its handler, up to 3,915
  clocks measured for the kernel's hold steps (`docs/research/perf-log.md`), so the worst is
  about 7,690, under the 8,295-clock limit.
- **A refusal.** A band whose `MOVER` leaves units outstanding after a device refusal returns
  `CONS32_DEVICE_REFUSED`.
- **Pane and scene sessions** get `CONS32_GFX_REFUSED`: a pane session's raster is its own surface,
  and a scene session has no raster.
- **Cost.** 320 × 240 bytes measured 231,437 edges in the GUI's pixel pane (`make bench-gui`): the
  `MOVER` at about 198,000 and 60 bands' route checks and descriptors, about 430 edges each with
  the call's own checks. With 80 bands and `gfx_guard`'s checks it was 267,956.

## Writing glyph rows

| Call | Result |
| --- | --- |
| `Cons32DeviceStatus gfx_glyph_rows(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t stride, uint32_t count, uint32_t rows)` | Copies `rows` rows of `count` cells, row r from `cells + r × stride`, into the map from column x of row y; OK, INVALID, REFUSED |

[`gfx_glyph_cells`](libgfx-v1.md#glyph-plane) for many rows in one call: the GUI writes the rows
of a text pane that changed with one call a run instead of one a row (ADR 0028 Amendment 2).

- **Checks.** Those of `gfx_glyph_cells`: an open session in a 1024 mode that is not closing,
  `CONS32_DEVICE_INVALID` otherwise, and `CONS32_GFX_REFUSED` in a pane or scene session. x is 0
  to 127 and `x + count` at most 128; y is 0 to 95 and `y + rows` at most 96; `stride`, in cells,
  is at least `count` and at most 65,536; the source's `((rows − 1) × stride + count) × 4` bytes
  are an aligned RAM buffer. Otherwise `CONS32_DEVICE_INVALID`, writing nothing. A count or rows
  of 0 returns OK, writing nothing.
- **The copy** is one `MOVER`, RAM to map, on the word path. A source that meets the live
  data-stack homes, which a `MOVER` may not read, is copied a row at a time through
  `gfx_glyph_cells`'s staged moves instead. A refusal returns `CONS32_DEVICE_REFUSED`; the rows
  before it are written.
- **Cost.** About 13.5 edges a cell: 5,504 cells, a 128 × 43 pane, measured about 73,000 edges.

## Moving glyph cells

| Call | Result |
| --- | --- |
| `Cons32DeviceStatus gfx_glyph_move(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy, uint32_t w, uint32_t h)` | Moves the w × h cells at (sx, sy) of the map to (dx, dy); OK, INVALID, REFUSED |

A map-to-map move, so a text pane that scrolls moves the rows it keeps instead of writing them
again from RAM.

- **Checks.** The session's, as for `gfx_glyph_rows`. Both rectangles lie on the 128 × 96 map;
  otherwise `CONS32_DEVICE_INVALID`. A move within one row whose two ranges overlap is
  `CONS32_DEVICE_INVALID` too, since each row is one upward `MOVEW`. An empty rectangle, or one
  moved to itself, returns OK, writing nothing.
- **Order.** A `MOVEW` a row. The rows go top down when the rectangle moves up and bottom up when
  it moves down, so a rectangle that overlaps its destination reads each source row before it is
  overwritten, and the cells end as if copied at once.
- **A refusal** returns `CONS32_DEVICE_REFUSED` with the rows before it moved.
- **Cost.** About 12.5 edges a cell: 29 rows of 80 measured about 29,000 edges in the GUI's
  scroll. A map-to-map word costs about what a word from RAM does; the call saves the conversion
  and the calls.

## Scene sessions

A game in a pane draws with the scene engine, which the graphics owner lends it with
[`SceneLease`](kernel-v6.md#the-scene-lease) (ADR 0028 Amendment 1 §A4). The lease is cooperative:
the library checks it on every scene call, with `SceneLessee`, inside the same span with
interrupts off as the call's writes, so a return of the lease cannot fall between the check and
the writes.

- **Opening.** When `SceneLessee()` is the caller's own task id, `gfx_open(CONS32_GFX_DEFAULT, 0)`
  opens a **scene session** and returns `CONS32_DEVICE_OK` at once; `gfx_open_begin` returns OK
  too. Every other mode returns `CONS32_GFX_REFUSED` and opens nothing: the raster modes belong
  to the owner. A scene session has no raster and writes no register as it opens. It belongs to
  the task that opened it, as v1's session does, and a program has one session at a time, so a
  thread of the owner's program cannot open one while the owner's session is open.
- **What works.** The scene calls of v1 with their arguments, validation and results:
  `gfx_tile_upload`, `gfx_map_upload`, `gfx_scene_palette_set`, `gfx_scene_palette_get`,
  `gfx_scene_size`, `gfx_scene_background`, `gfx_scene_sprite`, `gfx_sprites_disable`,
  `gfx_scene_submit`, `gfx_scene_poll` and `gfx_scene_wait`; the Copper calls for
  `CONS32_GFX_COPPER_SCENE`; and `gfx_wait_frame`, which sleeps with the kernel's `WaitFrame`
  until the next vertical blank and gives the FRAME count after it (`gfx_wait_frame_begin`
  returns OK). The scene calls wait for an idle renderer as in v1, but never for the Blitter,
  which is the owner's, and check no raster route, since the session has none. The hardware
  refuses SUBMIT while the Blitter runs, though, and the owner may start it at any time, so
  `gfx_scene_submit` returns `CONS32_DEVICE_BUSY` and gives no fence while BLIT_STATUS BUSY is
  set, as in v1. It returns `CONS32_DEVICE_BUSY` whenever the hardware refuses the SUBMIT it
  writes, which it detects as the renderer still idle with PUBLISHED unchanged. The lessee submits
  again later. Tiles may also be
  written with `MOVER` and `MOVEK` through `cons32_block.h`, which reach tile RAM through the CPU.
- **What is refused.** Everything the owner keeps returns `CONS32_GFX_REFUSED` and touches
  nothing, after any argument check v1 makes: every drawing, bitmap, Blitter, Blitter queue, damage
  and present call (`gfx_blit` and `gfx_blit_key` among them, *ruling*: the Blitter stays with the
  owner), `gfx_palette_set` and `gfx_palette_get`, `gfx_scene_compose` (the presentation
  registers place the scene in the owner's pane), the Copper calls for
  `CONS32_GFX_COPPER_DISPLAY`, `gfx_buffered_bands`, `gfx_reveal`, `gfx_region_set` and the
  glyph-plane calls.
- **A returned lease.** Once the lease has returned, by `SceneReturn`, by a borrow, hold or
  resume of the owner's screen, or by the owner's end, each scene call of the session returns
  `CONS32_DEVICE_CONFLICT` and writes nothing, as a hardware session's calls do when its route
  changes. `gfx_close` still ends the session.
- **`gfx_close`** ends the session at once, writes nothing and keeps the lease, which
  `SceneReturn` or the task's end gives back.

**The owner's session while a lease is held.** In the graphics owner's hardware session, the
scene calls listed under *what works* return `CONS32_GFX_REFUSED` and write nothing while
another task holds the lease. `gfx_scene_compose` stays the owner's and works throughout; while
a lease is held it does not wait for the lessee's render to finish, since the presentation
registers are latched at each vertical blank. `gfx_open` and `gfx_close` of the owner's session
write GRAPHICS_RELEASE, which clears both working Copper selects; while a lease is held they
write the scene select back at once, in the same span with interrupts off, so the lessee's scene
Copper stays selected. The other calls are unchanged.

## Verification

`make test-libgfx` runs `tests/integration/graphics/pane.c` through
`tests/integration/kernel/libgfx_pane.sh`. From SHELL it makes a 64 × 32 pixel console and starts
a thread on it, which:

- checks that `CONS32_GFX_BUFFERED_1024` and `CONS32_GFX_DIRECT_640` are refused, that DEFAULT
  opens a pane and that a second open is BUSY;
- checks the refused calls above;
- fills, plots, draws a line and the glyph A, then XOR fills and draws an XOR outline twice, and
  checks the surface bytes against Font RAM and the line's tie rule;
- copies a heap bitmap, copies the result one pixel right within the surface, keyed-blits the
  bitmap at (60, 30), where the surface clips it, expands a 1-bit bitmap on the CPU, and scrolls
  a box within the surface down by 2 rows and up by 1;
- fills at negative coordinates, draws a line through a narrow clip, and draws text on each
  path: opaque from the atlas, through the step form at an odd column, XOR transparent over it,
  and XOR opaque cut by a clip at an odd column, checking every pixel against Font RAM;
- checks the palette calls and `gfx_wait_frame`, and closes and reopens the session.

After each of the thread's three presents the program takes the damage as the console's owner:
the whole surface, the union of the bitmap draws, then the union of the clipped draws and the
text. The v1 fixtures run unchanged on the
system console, a text console.

The core probe of `make test-libgfx` (`tests/integration/kernel/libgfx/transfers.c`) copies a
RAM rectangle with `gfx_raster_copy` and checks its corners on the draw page, its argument
checks (a stride of `0x80000000` over 3 rows among them) and an empty rectangle; it prints the
masked spans above as `LIBGFX raster copy edges`; after a GRAPHICS_RELEASE has moved the route, as a borrow does, the call returns
`CONS32_DEVICE_CONFLICT` and the marked raster byte is unchanged. The GUI's pixel panes use it
(`make test-gui`).

The glyph probe of `make test-libgfx` (`tests/integration/graphics/glyphs.c`) checks that
`gfx_glyph_rows` and `gfx_glyph_move` give `CONS32_DEVICE_INVALID` with no session and in a 640
mode, writes three rows of four cells from a source with a stride of six, moves them up a row and
back down, refuses a move within one row whose ranges overlap and the out-of-range cases, and
moves a run to another place in its row. The pane probe checks that a pane session gets
`CONS32_GFX_REFUSED` from both.

The same target runs `tests/integration/kernel/libgfx/text.c` in a `CONS32_GFX_BUFFERED_1024`
session for [raster text](#raster-text): a three-glyph string as one queue, opaque and
transparent; 128 glyphs in XOR opaque over a filled row, whose background needs two fill bands;
a glyph that the clip cuts inside its byte and two glyphs cut by the page's left edge; and the
step interface run to its end and cancelled after its first glyph. `tests/benchmarks/gfx-text.sh`
measures raster text against expand and queue calls made by the program, and never asserts.

`make test-scene-lease` runs `tests/kernel/programs/scenepane.c` through
`tests/integration/kernel/scene_lease.sh`: the owner in raster 1 leases the scene to a game,
which finds the Blitter and `gfx_scene_compose` refused, writes a tile with `MOVER`, draws a
backdrop and a sprite in a scene twice the pane's size and traps; `frame_read` then shows the
scene inside the pane rectangle only, and a second lessee opens a session, returns the lease and
gets `CONS32_DEVICE_CONFLICT`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
