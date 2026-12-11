<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBGFX guest ABI v3: the V2 frame builder

**Status:** Draft. It is part of [LIBGFX v3](libgfx-v3.md) and is written ahead of its
implementation. Items marked *ruling* were decided by the writer and are listed under
[Rulings](#rulings).

This page specifies what the V2 driver of LIBGFX v3 writes to the Graphics V2 device: where it
keeps things in VRAM, how it lays out the working set, how it commits a frame, and how it turns
V1 scenes and drawing calls into commands. It is a contract between LIBGFX builds, the kernel and
the differential tests. Programs see only the calls of [LIBGFX v3](libgfx-v3.md).

The device side is [peripherals v14](../devices/mmio-v14.md), the
[upload window](../devices/mmio-v14-upload.md), the
[command-list ISA](../graphics/command-list-v1.md) and the
[pixel-processor ISA](../graphics/pixel-processor-v1.md).

## VRAM map

The driver divides VRAM by fixed addresses (*ruling F1*). Every region starts on a 64 KiB upload
page, so a lock on one region never refuses an upload to another. The two scene pages share a
page, and they are always referenced together.

| VRAM range | Bytes | Use |
| --- | ---: | --- |
| `000000–0BFFFF`, `0C0000–17FFFF` | 2 × 786,432 | Raster pages 0 and 1 of the 1024 × 768 modes: the reset bindings |
| `180000–1CAFFF`, `1CB000–215FFF` | 2 × 307,200 | Scene pages 0 and 1: the reset bindings |
| `220000–2DFFFF`, `2E0000–39FFFF` | 2 × 786,432 | Raster pages 0 and 1 of the 640 × 480 modes |
| `3A0000–3DFFFF` | 262,144 | Tile store: tiles 0 to 8,191, 32 bytes each |
| `3E0000–3EFFFF` | 65,536 | Map store: map 0, then map 1, 32,768 bytes each |
| `3F0000–3FFFFF` | 65,536 | Scene staging: row tables and unaligned map pieces |
| `400000–4FFFFF` | 1,048,576 | Raster staging: `gfx_raster_copy` rows and text images |
| `500000–5FFFFF` | 1,048,576 | Bitmap heap |
| `600000–7FFFFF` | 2,097,152 | Unused: the kernel saves nothing ([kernel v9](kernel-v9.md#what-is-not-saved)); its use is decided at the cut-over |
| `800000` to `VRAM_SIZE − 1` | At least 8 MiB | Asset heap, for LIBG2's [assets](libg2-v1.md#assets); LIBGFX allocates nothing here |

- The tile and map stores hold exactly what V1's tile RAM and maps hold, at the same offsets, so
  `gfx_tile_upload` and `gfx_map_upload` keep their addressing.
- The stores, the bitmap heap and the raster pages keep their contents between sessions, as V1's
  graphics memory does, while one program owns the screen. A hold, a return or a resume saves
  none of them ([kernel v9](kernel-v9.md#what-is-not-saved)). Both staging areas are scratch.
- **Raster staging** is taken in runs (*ruling F12*). A batch takes its extents, each a multiple
  of 4 bytes, from one run of the area. Its commit names them through surfaces, so the device
  locks their 64 KiB pages until its frame is published. The next batch therefore starts its run
  on the larger free side of those pages, and from the start of the area once the earlier frame
  is published. A batch whose run is used up is flushed, and a request that no free side can hold
  waits one more frame, after which the whole megabyte is free: a full 1024 × 768 page fits.
- The bitmap heap is larger than V1's 244 KiB of scratch, so every allocation that fits V1 fits
  V2. A program near V1's limit may get `CONS32_DEVICE_NO_SPACE` on V1 only.

## The working set

The working set is shared by at most two sessions: the graphics owner and a scene lessee. It is
split into an **owner part** and a **scene part** (*ruling F2*). With no lease, the owner's
session writes both.

### The list bank

| Words | Contents |
| --- | --- |
| 0 | The owner gate |
| 1–511 | The owner part: transfers, ending with `JUMP 512` |
| 512 | The scene gate |
| 513–1,022 | The scene part: loads and the scene's bands, ending with `JUMP 1023` |
| 1,023 | `END` |

A **gate** is one word. *Armed*, it is `FENCE`, and execution falls into the part. *Disarmed*, it
is a `JUMP` past the part: `JUMP 512` for the owner gate, `JUMP 1023` for the scene gate. The
pre-pass follows control flow, so a disarmed part is never decoded and may be half-written.

### The descriptor bank

| Slots | Contents | Written by |
| --- | --- | --- |
| 0 | The frame descriptor | The owner: pages, valid bits and the raster flip. The scene holder: SCENE_SIZE and the scene flip |
| 1–15 | Owner surfaces: slot 1 the raster back page, slot 2 the raster front page, the rest assigned for each batch | Owner |
| 16–31 | Scene surfaces: the scene back page, the stores, scene staging, and the TRAM tilesets, maps and row tables | Scene holder |
| 32–159 | Sprite descriptors 0 to 127 | Scene holder |
| 160–164 | Programs: backdrop, plain background, affine background, plain sprite, affine sprite | Scene holder |
| 165 | The uniform block for `UNIL` | Scene holder |
| 166–191 | Scene transfer descriptors | Scene holder |
| 192–254 | Owner transfer descriptors | Owner |
| 255 | The gate record | Both |

- **Surface slots** are written with word 3 last, so a slot is either complete or has VALID
  clear at every instant another session might commit.
- **A batch withdraws the surfaces of the one before it**: it clears VALID in each of the slots 3
  to 15 that batch assigned, when it takes the owner part (*ruling F13*). A set's reference mask
  is taken from every valid surface in its bank, used or not, so a stale slot would lock a
  bitmap or a staging run against uploads for as long as any later frame was in flight.
- **A batch without a scene.** When the owner holds scene authority and its batch has no scene,
  it also uses slots 32 to 191 for transfers: 223 a frame instead of 63. It takes slots 192 to
  254 first. A batch that reaches slots 160 to 165 overwrites the programs and the uniform
  block, which the driver writes again before its next scene.
- **Scene surfaces** have fixed slots (*ruling F14*):

  | Slot | Surface | Space |
  | ---: | --- | --- |
  | 16 | The scene back page: display role 2, stride 640 | VRAM |
  | 17, 18, 19 | The tile store, the map store and scene staging, each as rows of 256 bytes | VRAM |
  | 20, 21 | Input TRAM and map RAM as rows of 256 bytes: the destinations of `LOAD` | TRAM |
  | 22, 23 | BG0's and BG1's resident tile block, 4 bpp, 128 pixels by 512 rows | Input TRAM |
  | 24 | The sprites' tiles: the first 262,144 bytes of input TRAM, 4 bpp | Input TRAM |
  | 25, 26 | BG0's and BG1's resident map, `2 × mw` bytes by `mh` rows | Map RAM |
  | 27–29 | The row tables | Input TRAM |

  Slots 17 to 19 are valid only in a set whose scene part copies from them. A scene that loads
  nothing leaves them invalid, and the owner's next batch clears them when it takes the owner
  part, so a frame locks a store against uploads only when it reads the store.
- **The gate record** is never named by a command. Word 0 is 1 while the owner part is armed and
  word 1 its *stamp*. Words 2 and 3 are the same for the scene part. The other words are zero. A
  stamp is the COMMIT_SEQ value of the commit that first carried the armed part.

## Committing a frame

A session commits in one span with interrupts off (*ruling F3*). The span is bounded: its work was
prepared in the session's disarmed part before the span began.

1. If the commit state is VALIDATING, leave the span and wait or return `CONS32_DEVICE_BUSY`.
2. Read FRAME_COMMIT. For each armed part whose stamp `s` has `(FRAME_COMMIT − s) mod 2^32`
   below 2^31, the frame that ran it has started: disarm its gate, clear its flip bit and clear
   its armed word. This is done for the other session's part as well as the caller's.
3. Write the caller's flip bit, and for a scene SCENE_SIZE. Arm the caller's gate with the stamp
   `COMMIT_SEQ + 1`. If the part was still armed from a commit that has not started, keep its
   stamp.
4. Write 3 to GFX_CONTROL, STOP and ONCE, and then 1 to COMMIT.

After the span the session waits for the copy window to end, 5,120 edges.

- **PENDING.** In a second span the session reads the commit state again and, if it is still
  PENDING, writes 2 to GFX_CONTROL: ONCE with STOP clear. The next vertical blank at which the
  frame state is IDLE starts the frame, and ONCE sets STOP again at that start.
- **REFUSED.** The session disarms its own gate and reports `CONS32_DEVICE_IO`. Each part is
  kept within half of the command and cost caps, so two parts together cannot be refused for
  their size, and a refusal is a library fault.

**Why no list runs twice.** STOP is clear only while a commit is PENDING, because every commit
sets STOP first and only an observed PENDING clears it. A start with a commit PENDING activates
that commit, and ONCE stops the device at the same start. The active set therefore never
restarts. A part stays armed across a later commit only until its frame has started, and step 2
disarms it before any commit that would carry it a second time.

**Merging.** A commit made before an earlier one has started discards the earlier pending set.
Nothing is lost: the earlier part is still armed in the working set, so the new set carries both.
This is how a lessee's scene and the owner's drawing meet in one frame.

**Waiting.** Frames start and publish only at vertical blanks. The driver sleeps in the kernel's
`WaitFrame` and reads FRAME_COMMIT and FRAME_PUBLISHED when it wakes. A fence is its commit's
stamp. It has *started* when FRAME_COMMIT has reached it, and is *published* when FRAME_PUBLISHED
has reached the FRAME_STARTED value the driver read on seeing the start.

**Release.** GRAPHICS_RELEASE discards a commit that has not started. Its part stays armed, and
`gfx_open` disarms the opener's own gate after its release. A session sees a release that was not
its own in GFX_CONTROL: its commits set ONCE, the device keeps it, and only GRAPHICS_RELEASE
clears it. With ONCE clear, or RASTER or MODE changed from the session's values, the session's
drawing, flushing and presenting calls return `CONS32_DEVICE_CONFLICT` (*ruling F11*).

## Uploads

- **A chunk** is one accepted OPEN and its pushes, at most 1,024 bytes, in one span with
  interrupts off. The pushes are one block store to the window.
- **OPEN results.** Result 1 or 2 is busy: the driver leaves the span and tries again after a
  yield. Result 4 is a lock: the driver tries again after each vertical blank. The lock is the
  pending set's, or the active set's while the device is not stopped, so it ends when a frame
  starts that does not name the pages, and at the latest when the frame in flight is published.
  A stopped, idle device that still reports a lock is a library fault. Under a list that runs
  freely, with neither STOP nor ONCE in GFX_CONTROL, it returns `CONS32_GFX_REFUSED` instead;
  only LIBG2's [raw list mode](libg2-v1.md#raw-list-mode) commits such a list. Result 3 is a library fault and returns
  `CONS32_DEVICE_IO`.
- **The source.** A chunk's words are stored from where they lie in RAM when they are
  word-aligned and outside the data-stack homes, which a block store may not read. Other bytes
  are first moved into the driver's 1,024-byte chunk buffer.
- **Alignment.** An upload is a word-aligned range of whole words. Tiles, bitmap rows, staged
  rows and assets are. A row shorter than its stride is padded with zero bytes inside the stride.
  A map upload that starts or ends on an odd entry sends that entry to scene staging, and a
  `COPY` at the head of the next scene part places its two bytes, since the driver cannot read
  the neighbouring entry back. Sixteen entries wait at most, a word each in the first 64 bytes of
  scene staging (*ruling F16*). An entry written again takes the place of its earlier value, and
  one that a later upload covers with whole words is dropped. An upload counts the places that
  its odd entries need, two at most, before it stages either. With too few left, the driver
  commits a frame whose scene part holds only the `COPY`s of the entries that wait, without the
  scene flip, and waits for its publication, or with interrupts off returns
  `CONS32_DEVICE_BUSY` once it is committed, with no entry of that call staged or placed.
  The `COPY`s take scene transfer descriptors, as the loads do: the plan counts both, and a
  submit whose loads do not fit beside the staged entries commits them first, in a frame with
  the loads that do fit ([the plan](#the-plan)).
  `gfx_close` commits it for the entries that still wait. An upload to a store forgets what TRAM holds of the range, so the next scene
  loads it again.
- **Before a commit** the driver waits for its own uploads to drain, so the device never defers
  one of its frames: a commit span that finds an upload open or draining is left, as one that
  finds the commit state VALIDATING is.
- **Bitmaps a batch names.** An upload to a bitmap, or its free, first flushes the batch if one
  of its surfaces is at the bitmap's address. The free then waits until no flushed batch that
  has such a surface is still unpublished. The driver keeps the surface addresses of the last two
  flushed batches for this, since one frame can run while one commit waits behind it.
- **`gfx_raster_copy`** stages its rows in one of three layouts and names them with one surface.
  Rows whose stride is a multiple of 4 and that are at least 64 bytes wide are uploaded from
  where they are, from the word that holds their first byte: as one range when the rows are at
  most 128 bytes apart, with the surface's stride the caller's, else a row at a time. The `COPY`
  skips the bytes before the first pixel with its SRC_XY. All other rows are packed, each padded
  to a multiple of 4.

## Residency

TRAM contents persist between frames, so the driver keeps a table of what is resident and loads
only what a scene lacks (*ruling F4*). The table belongs to the session that holds scene
authority and is emptied at open and when a lease changes hands. A streamed
frame empties it too, and then enters what the frame itself left in place ([the plan](#the-plan)).

### Units

| Need | Unit | Space | How the scene names it |
| --- | --- | --- | --- |
| A background's tiles | Its whole 1,024-tile block, 32,768 bytes | Input TRAM | A 4 bpp tileset surface whose BASE is the block's resident offset. The LAYER uniform carries tile base block 0, so `TILE` reads the same tile bytes as V1 |
| A background's map | The whole map at the size its control word selects: `2 × mw × mh` bytes | Map RAM | A map surface at its resident offset |
| A sprite's tiles | The run of `W × H` tiles from its tile base, taken modulo 8,192 | Input TRAM | One tileset surface over the first 262,144 bytes of input TRAM, or all of it if smaller. The descriptor's tile base is rewritten to the run's resident offset divided by 32 |
| A row table | `4 × k × height` bytes | Input TRAM | The surface `ROWTAB` binds |

A sprite run that wraps past tile 8,191 is loaded as two pieces placed end to end, so the
rewritten base never wraps. Runs that overlap or touch share one resident extent. A sprite whose
tiles lie inside a resident background block uses the block, when the block lies in the first
262,144 bytes of input TRAM.

**Extents are whole rows of 256 bytes** (*ruling F15*), in the store and in TRAM. A need is
rounded out to them: a sprite's run from the 256-byte row that holds its first tile to the one
that holds its last, at most seven tiles more at each end. A background's block and each map
size are whole rows already. One surface over each store and one over each TRAM space, 256 bytes
wide, then name every extent as a rectangle, and a `LOAD` is `256 × rows`. The driver places what
sprites sample from the start of input TRAM upwards and the rest from the end of its space
downwards.

### The plan

At `gfx_scene_submit` the driver lists the scene's needs in painter's order and chooses the first
of these that works.

1. **Resident.** Everything fits in TRAM together (*ruling F17*): laid out with nothing else in
   TRAM, what the sprites sample fits the first 262,144 bytes of input TRAM, all the tiles fit
   input TRAM and the maps fit map RAM. The driver then makes every need resident.
   - It keeps what is resident. Where a need has no room, it evicts the least recently used
     extent of that space that the scene does not need, and tries again. An extent is used by
     every scene that samples it.
   - When nothing is left to evict and a need still has no room between the extents that stay,
     the driver lays TRAM out anew and loads every need.
   - It issues a `LOAD` for each missing extent before `BANDS`. A load is one transfer, and two
     for a run that wraps past tile 8,191. If the loads and the staged map entries need more
     transfer descriptors than slots 166 to 191 give, the driver first runs frames that only
     load (*ruling F19*): each holds the staged entries' `COPY`s and as many loads as fit, has
     no scene flip, and is published before the driver plans what is left.
   - The driver lists at most 48 needs. Of more separate sprite runs than that it joins the
     nearest two, with the rows of the store between them, so their number refuses no scene.
     Runs that wrap are not joined: a scene is refused for the number of its needs only when
     the list is full and holds no two runs that can be.
2. **Streamed.** The driver cuts painter's order into the fewest consecutive groups that each
   fit by the same rule. The band body then holds, for each group, its `LOAD`s and its draws,
   and the output buffer carries the picture from one group to the next (*ruling F18*).
   - A group has TRAM to itself while it draws: what its sprites sample is placed from the start
     of input TRAM upwards, and its blocks and maps from the end of their space downwards. A
     layer's surfaces and a sprite's rewritten tile base are those of its own group.
   - The backdrop, which samples nothing, is drawn before the first group's loads.
   - **A band loads only what was written over** (*ruling F20*). The groups' extents lie over
     one another, so the driver cuts each extent into ranges of whole rows by what the row holds
     when its group comes to draw. The groups write a row of TRAM in the order they draw, and
     the last group of one band comes before the first group of the next.
     - A row that no other group writes, and a row whose first writer of a band finds that the
       band's last writer left the same bytes there, is loaded once, by a `LOAD` before `BANDS`.
     - A row that the group before it, of those that write the row, left with the same bytes is
       not loaded.
     - A row that the group before it left with other bytes is loaded in every band, by a `LOAD`
       at the head of its group.

     Two extents put the same bytes in a row when they place the same row of a store there. Two
     layers on two blocks that fill input TRAM, under sprites whose tiles take two rows of it,
     so load 512 bytes for each group in a band, and everything else once.
   - **What was loaded once stays resident.** Nothing writes other bytes over those rows during
     the frame, so they hold their bytes after it. Once the frame is committed the driver
     empties the residency table, since the bands wrote over the rest, and enters those ranges.
     The next streamed frame issues no `LOAD` for a range that the table holds at the same
     place, so a streamed scene shown again loads only the rows of its bands, and a resident
     plan keeps the ranges that hold a whole need. They are forgotten as any resident extent
     is: by an upload to their bytes, by eviction, and by whatever empties the table.
   - The ranges each take a transfer descriptor, two for one that passes the end of the tile
     store. When the ranges of a plan would take more than the 26 of a scene part, the driver
     does not cut: every group loads its whole extents in every band, and nothing stays
     resident after the frame.
   - The loads share the 26 transfer descriptors with the staged map entries. When they do not
     fit beside them, a frame that only places the entries comes first.
3. **Refused.** A group of one item that does not fit, a plan whose groups have more than 26
   extents between them, where a run that wraps is two, a scene part that would pass word 1,022,
   decode more than 2,048 commands or cost more than half of `FRAME_COST_MAX` returns
   `CONS32_DEVICE_NO_SPACE`. Nothing is drawn and the batch keeps its other drawing.

**A frame that only loads or places** is committed by `gfx_scene_submit`, which waits for its
publication before it goes on. With interrupts off it cannot wait: it commits that frame and
returns `CONS32_DEVICE_BUSY`, and the submit after the frame's publication goes on from there,
so every retry makes progress (*ruling F19*). The frame carries the batch's drawing, as a
scene's frame does.

The pixel processors treat a tile or map entry outside its surface as transparent. The plan never
relies on that: every sampled byte of an accepted scene is resident.

## Building a scene

The scene part renders the scene record into the scene back page and sets the scene flip bit.

- **The target** is surface slot 16: display role 2, the scene width and height, stride 640, 8 bpp.
- **Bands.** The band height is the largest h with `Wp × h ≤ TRAM_OUTPUT_SIZE`, at most the scene
  height and at most 1,024, where Wp is the width rounded up to a multiple of 4. A 640-wide scene
  on a minimum machine has 51-row bands, ten of them at 480 rows.
- **Order.** The band body draws V1's painter's order
  ([peripherals v4](../devices/mmio-v4.md#layer-priority-and-tie-breaking)): the backdrop, then for
  priority 3 down to 0, BG1 if it has that priority, BG0, and that priority's accepted sprites
  from the highest index to the lowest.
- **Programs** are the five of the
  [V1 equivalence table](../graphics/pixel-processor-v1.md#v1-equivalence). The backdrop program
  reads its colour from uniform U0 with `LDU`, so a row table can change it. They read binding S0
  for the sprites' tiles, S1 for a background's map and S2 for its tile block.
- **Backgrounds.** For each enabled layer the body binds its tileset and map with `SURF`, loads
  SCROLL, LAYER, the matrix and the reference point with `UNIL` from slot 165, and issues one
  `DRAW` of the whole target. A disabled layer is not drawn. Slot 165 holds BG0's SCROLL and
  LAYER in words 0 and 1 and BG1's eight uniforms, U16 to U23, in words 2 to 9.
- **Sprites.** The driver writes each accepted sprite's words to its slot with the rewritten
  tile base and issues one `DRAWD`. It writes the words that `DRAWD` reads: 0 to 3 of a plain
  sprite and 0 to 9 of an affine one. A slot is written only when it is out of date: after a
  call that set the sprite, after a batch that used slots 32 to 159 for transfers, and after a
  change of what is resident, which may move the sprite's tiles. It selects the plain or affine program with `PROG` only when
  the kind changes. Dropped and disabled sprites are not emitted, so the list holds no `SKIPZ`.
- **The sprite budget** is applied first, by the
  [rule](libgfx-v3.md#the-sprite-budget) of LIBGFX v3.

### The scene Copper

A committed scene-domain list is compiled into row tables, which replace the V1 scene Copper
(*ruling F5*). Its targets are those of [peripherals v5](../devices/mmio-v5.md#scene-targets).

| Target | Table | Words a row | Uniforms |
| --- | --- | ---: | --- |
| BACKDROP | Backdrop | 1 | U0 |
| BG0_SCROLL | BG0 | 1 | U16 |
| BG1_SCROLL only | BG1 | 1 | U16 |
| Any of BG1_PA to BG1_REF_Y | BG1 | 8 | U16 to U23, with U17 holding LAYER on every row |

- A table has one row for each scene row. Row y holds the values in force on V1 row y: the
  submitted register values, replaced by each MOVE from its own row to the end of the scene.
  Moves below the viewport write nothing.
- A table is built only for a layer that a MOVE names. The driver uploads it to scene staging,
  loads it into input TRAM and brackets that layer's `DRAW` with `ROWTAB` enable and disable.
- An empty or disabled list builds no table. The builder accepts only valid lists, so V1's
  invalid-list fallback cannot arise.

## Building the owner part

- **The raster** is slot 1, display role 1, the size and stride of the session's mode. Handle
  `CONS32_GFX_RASTER` means this surface.
- **The clip.** A rectangle the library has already clipped to the session clip, which is every
  fill, outline piece and band span, is issued as its clipped box on slot 1 (*ruling F10*). A
  call whose clipping the device must do, a line or an expand under a clip that is not the whole
  page, draws to a *window surface*: role 1, with BASE, width and height set to the clip
  rectangle. Coordinates are made relative to it, and the Blitter's own clipping to the
  destination surface gives V1's clipped pixels, including the bit offset of a clipped `EXPAND`
  and the skipped pixels of a clipped `LINE`.
- **Coordinates that do not fit.** A rectangle whose window-relative origin leaves the signed
  16-bit range lies wholly outside the clip and is dropped. A line with such an end point is
  stepped by the driver under the [v11 rule](../devices/mmio-v11.md#line) and issued as one
  `FILL` for each clipped run, which draws the same pixels. A run is the pixels of one row, for a
  line wider than it is tall, or of one column, that the clip keeps and the stepper visits one
  after another. LIBGFX coordinates are themselves signed 16-bit values, so this arises only
  under a clip whose left or top edge is not 0.
- **Blits** carry the box that the shared code clipped to both surfaces and the session clip, on
  slot 1 or a bitmap's surface, as fills do. `CONS32_GFX_RASTER` as a source is slot 1 too: the
  draw page.
- **An expand's source** is the bitmap as a 1 bpp surface: its base and stride, and
  `min(8 × width, 4,096)` pixels a row, the widest a surface may be.
- **Bitmaps** are VRAM surfaces in the bitmap heap, 8 bpp, or 1 bpp when used as an `EXPAND`
  source. Each batch assigns them slots from 3 to 15.
- **Logic mode.** Every transfer carries the session's mode in its MODE word, except the `COPY`
  of `gfx_raster_copy` and the page sync below, which are replace.
- **Text.** The driver packs the string's n glyphs from its RAM font cache into a 1-bit image,
  `4 × ceil(n / 4)` bytes a row and 16 rows, uploads it to raster staging and issues one
  `EXPAND` of `8 × n` by 16 pixels from it, as a 1 bpp surface, to the window surface of the
  clip, at the string's origin relative to the clip. In replace, opaque text carries its
  background in the `EXPAND`. In a logic mode it is a `FILL` of the clipped box with the
  background and then a transparent `EXPAND`, both in one batch. The transfers, the staging
  extent and the surfaces are taken in the batch before the image is uploaded, and the transfers
  are appended after it, so a call that fails has recorded nothing. The font cache is 4,096 bytes
  of RAM: a glyph's 16 rows are read from Font RAM on its first use after an open or a
  `gfx_font_reload`.
- **The queue.** An entry of [the queue](libgfx-v3.md#the-queue) is kept in RAM as the transfer
  it will be and the two surfaces it names: a `FILL`, `COPY` or `KEY` with the box that the
  shared code clipped, an `EXPAND` on the window surface of the clip at its add, or a `LINE` on
  slot 1, since V1 queues a line only with the clip at the whole page. The submit records the
  entries in order, each as a drawing call records its transfer, so they take the batch's
  transfer and surface slots and its cost. An entry that does not fit flushes the batch, and
  the entries after it wait for the next batch, which takes them before anything else.
- **A direct session** flips at every flush that has drawing, and a flush with none starts no
  frame. Its next owner part begins with one replace `COPY` from the raster front surface, slot 2
  with role 3, to the raster, covering the bounding box of what the previous frame drew. Both
  pages then hold the same picture (*ruling F6*). The session's first frame copies the whole
  page, because the two pages hold unrelated pictures when it opens (*ruling F9*).
- **A full batch.** The driver sums the frame cost as it records. It flushes when the next call
  would pass word 511, the transfer slots, the surface slots, raster staging or half of
  `FRAME_COST_MAX`. The frame is then one without a flip, which draws
  the back page and leaves the display as it is. In a direct session the boxes it drew stay with
  the batch, so the copy after the next flip covers them too.
- **A call's transfers stay together.** The four fills of an outline are recorded in one batch or
  wait for the next, so a batch that fills up between them cannot draw part of a call twice.

## Sharing the set

While a [scene lease](kernel-v6.md#the-scene-lease) is held, the owner writes only the owner
part and the lessee only the scene part. Each commits with the procedure above, and each tests
the lease inside its commit span, as v2 tests it inside every scene call.

- The lessee's uploads go to the tile store, the map store and scene staging. The owner's go to
  raster staging and the bitmap heap.
- The lessee holds the residency table. The owner issues no TRAM transfer while a lease is held.
- When the lease returns, the owner disarms the scene gate in its next commit span unless it
  submits a scene of its own.
- The owner's `gfx_open` and `gfx_close` write GRAPHICS_RELEASE, which discards a commit that
  has not started. The lessee's scene part stays armed and runs with the next commit.

## Rulings

| Ruling | Decision |
| --- | --- |
| F1 | The fixed VRAM map. The reset display bindings are the 1024 raster pair and the scene pair. 2 MiB is reserved for the kernel, unused since [kernel v9](kernel-v9.md#what-is-not-saved) |
| F2 | The working set has an owner part and a scene part behind one-word gates, with fixed slot ranges and a gate record in slot 255 |
| F3 | The commit procedure: disarm what has started, arm, set STOP and ONCE, COMMIT, and clear STOP only on an observed PENDING |
| F4 | The residency units and the three-step plan. Loads may be spread over load-only frames |
| F5 | The scene Copper becomes one row table per affected layer, expanded to every scene row |
| F6 | A direct session keeps its two pages equal with one `COPY` of the last frame's bounding box |
| F7 | The band height is the largest that fits the reported output TRAM |
| F8 | A flush forced by a full batch draws the back page without flipping it |
| F9 | A direct session's first frame copies the whole front page to the back page. A direct flush with no drawing starts no frame |
| F10 | Fills, outlines and band spans are issued on slot 1 as the boxes the library clipped. Window surfaces serve lines and expands, so a clip change costs a fill no surface slot |
| F11 | A lost display is ONCE clear in GFX_CONTROL, or a RASTER or MODE that is not the session's |
| F12 | Raster staging is taken in runs, one a batch, beside the pages of the run whose frame is still in flight |
| F13 | A batch clears VALID in the surface slots of the batch before it, so a frame locks only what its own batch names |
| F14 | The scene surfaces have fixed slots, 16 to 29. The three in VRAM are valid only in a set whose scene part copies from them. Task 8 ruling, accepted by the owner 2026-12-11 |
| F15 | A resident extent is whole rows of 256 bytes, so a sprite's run is rounded out by at most seven tiles at each end. Task 8 ruling, accepted by the owner 2026-12-11 |
| F16 | At most sixteen odd map entries are staged. One more commits a frame that only places them, and so do a submit that needs their transfer descriptors for its loads and the close of the session. Task 8 ruling, accepted by the owner 2026-12-11 |
| F17 | A scene is resident when its needs fit TRAM laid out from nothing. The driver then evicts by least recent use, and lays TRAM out anew when the extents that stay leave a need no room. More separate sprite runs than the 48 listed needs are joined, not refused. Task 9 ruling, pending the owner's acknowledgement |
| F18 | A streamed group has TRAM to itself while it draws. Staged map entries that leave its loads too few transfers are placed by a frame of their own first. Task 9 ruling, pending the owner's acknowledgement. Its first form, in which every band loaded every group whole and the frame left nothing resident, is replaced by F20 |
| F19 | Loads beyond a part's 26 transfers go into frames that only load, each published before the next is planned. With interrupts off the submit commits such a frame, or the frame that places staged entries, and returns `CONS32_DEVICE_BUSY`; so does a `gfx_map_upload` that finds its sixteen places taken. Task 9 ruling, pending the owner's acknowledgement |
| F20 | A streamed frame loads in each band only the rows that another group left with other bytes, and loads the rest once, before the bands. The rows loaded once are resident after the frame, entered in the residency table once it is emptied, so the next streamed frame does not load them again; they are forgotten only as the table's other entries are, of which `gfx2_residency_reset` is still the one call that forgets all. A plan whose ranges need more than 26 transfers falls back to F18's first form. Task 9P ruling, pending the owner's acknowledgement |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
