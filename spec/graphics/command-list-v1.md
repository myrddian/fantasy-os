<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics command-list ISA v1

**Status:** Draft. It specifies the command processor of
[ADR 0038](../../docs/adr/0038-graphics-v2-contract.md) and is written ahead of its implementation.
Items marked *ruling* were decided by the writer and are listed under [Rulings](#rulings). Every
constant marked *provisional* waits for the board measurements that ADR 0038 requires.

The command processor (CP) walks a bounded list once per frame. It never touches pixels. It binds
state, dispatches rectangles to the [pixel processors](pixel-processor-v1.md) and transfers to the
Blitter, and it fixes the frame's cost. It is not a second CPU: every list terminates, and its
cost is known before it runs. [Peripherals v14](../devices/mmio-v14.md) defines the banks' three
copies, COMMIT and the frame state machine.

## Banks and words

A *set* is a list bank of 1,024 words and a descriptor bank of 256 slots, each slot 16 words.
All words are 32-bit little-endian. A list address is a word index, 0 to 1,023. Execution starts
at index 0.

A command is one header word followed by its argument words.

| Header bits | Field |
| --- | --- |
| 31:24 | Opcode |
| 23:16 | LEN: the number of argument words. It must equal the command's fixed count |
| 15:0 | IMM |

A zero word is `END`. Unnamed IMM and argument bits are reserved and must be zero.

## Descriptors

Descriptors are referenced by slot number and never copied into the list, so the CPU edits a
sprite without touching the list. Slots have fixed classes (*ruling C1*):

| Slots | Class | Used by |
| --- | --- | --- |
| 0 | Frame descriptor | Publication and display roles |
| 1–31 | Surface descriptors | `SURF`, `BANDS`, transfers |
| 32–255 | Free slots: sprite, transfer, program, remap and uniform data | `DRAWD`, `SKIPZ`, transfers, `PROG`, `RTAB`, `UNIL` |

A free slot has no type tag. The command that names it decides how it is read.

### Surface descriptor

| Word | Bits | Field |
| --- | --- | --- |
| 0 | 31:0 | BASE: byte address in the surface's space, or byte offset in its display page |
| 1 | 15:0, 31:16 | Width and height in pixels, each 1 to 4,096 |
| 2 | 31:0 | STRIDE in bytes, at least the row bytes |
| 3 | 2:0 | Format: 0 for 1 bpp, 2 for 4 bpp, 3 for 8 bpp |
| 3 | 6:4 | Space: 0 VRAM, 1 input TRAM, 2 map RAM, 3 output buffer 0, 4 output buffer 1 |
| 3 | 8 | Wrap, for pixel-processor fetches |
| 3 | 14:12 | Display role: 0 none, 1 raster back, 2 scene back, 3 raster front, 4 scene front |
| 3 | 31 | VALID |
| 4–15 | | Reserved, zero |

Row bytes are `ceil(width × bpp / 8)`. The *extent* is the byte interval from BASE through the
last byte of the last row, `BASE + (height − 1) × STRIDE + row bytes`, exclusive. It must lie
inside the space, whose size is VRAM_SIZE or the matching
[TRAM size](../devices/mmio-v14.md#machine-parameters). A surface with a display role has space
VRAM, its pair must be marked valid in the frame descriptor, and its extent must lie inside one
page of that pair. A surface with VALID clear is ignored by reference masks and may not be named
by a command.

### Frame descriptor and display targets

| Word | Field |
| --- | --- |
| 0, 1 | Raster pages 0 and 1: VRAM byte addresses, each of 786,432 bytes |
| 2, 3 | Scene pages 0 and 1: VRAM byte addresses, each of 307,200 bytes |
| 4 | SCENE_SIZE: width in bits 9:0 (1–640), height in bits 24:16 (1–480) |
| 5 | Flags: bit 0 raster pair valid, bit 1 scene pair valid, bit 4 flip raster at publication, bit 5 flip scene at publication |
| 6–15 | Reserved, zero |

A *display pair* is two pages of VRAM, of which the device shows one. The device holds one front
index per pair. The *front* page is page[index] and the *back* page is the other (*ruling C2*).

- A list reaches the pages only through surfaces with a display role. A back role resolves to the
  back page when the frame starts. A front role resolves to the front page and may only be a
  transfer source.
- At publication, a pair with its flip bit set exchanges front and back. The display then shows
  page[index] of each valid pair, with the scene size of word 4. A pair that is not valid keeps
  its previous binding.
- A frame that draws a pair's back page sets its flip bit. A frame that leaves a pair alone clears
  it, and that pair's picture stays.
- Page addresses are multiples of 4 inside VRAM. The pages of valid pairs are mutually disjoint.
  A flip bit requires its valid bit. A surface with no display role must not intersect a page of
  a valid pair, so a list cannot write a visible page.

A raster page is read with a stride of 640 or 1,024 by the RASTER register. A scene page has a
stride of 640.

### Other descriptors

- **Sprite descriptor.** The V1 16-word layout of the
  [graphics design](../../docs/superpowers/specs/2026-11-26-graphics-design.md#sprites), unchanged.
  Every bit pattern is valid.
- **Transfer descriptor.** See [Transfers](#transfers).
- **Program, remap table and uniform block.** Raw words, read as `PROG`, `RTAB` and `UNIL` state.

## Execution state

The CP holds this state. It is reset at the start of every frame, so a frame is a pure function
of the active set (*ruling C3*).

| State | Reset | Set by |
| --- | --- | --- |
| Surface bindings S0–S7 | Unbound | `SURF` |
| Program: first slot and word count | None | `PROG` |
| Uniforms U0–U31 | Zero, except U18 and U21, which are `00010000` | `UNI`, `UNIL`, `DRAWD` |
| Row table binding | Disabled | `ROWTAB` |
| Remap tables T0–T3 | Unbound | `RTAB` |
| Band: target, height, index | None | `BANDS`, `ENDB` |
| Loop stack, depth 2. Call stack, depth 4 | Empty | Flow commands |

Uniforms U0–U15 are general. U16–U27 are the sampling parameters the
[fused fetches](pixel-processor-v1.md#sampling-parameters) read. U28–U31 are reserved.

## Commands

Costs are in edges and are provisional. `c` is the cost of one execution.

### Flow

| Op | Command | IMM | Effect | c |
| --- | --- | --- | --- | ---: |
| `00` | `END` | 0 | Ends the list | 1 |
| `01` | `JUMP` | Target | Continues at the target, which must be above this command's index | 1 |
| `02` | `CALL` | Target | Pushes the next index and continues at the target, which must be above this command's index | 2 |
| `03` | `RET` | 0 | Pops and continues there | 2 |
| `04` | `LOOP` | Count 1–255 | Pushes the next index and the count | 1 |
| `05` | `ENDL` | 0 | Decrements the count. While it is nonzero, continues at the pushed index. Otherwise pops | 1 |
| `06` | `SKIPZ` | Slot in 7:0, bit in 12:8 | Skips the next command when that bit of word 3 of the slot is clear. Word 3 bit 0 is a sprite's enable | 2 |

`SKIPZ` skips a whole command with its arguments. The skipped command is decoded and counted, and
costs nothing more. It must not be `LOOP`, `ENDL`, `RET`, `BANDS` or `ENDB`.

### State

| Op | Command | IMM and arguments | Effect | c |
| --- | --- | --- | --- | ---: |
| `10` | `SURF` | Binding in 2:0, surface slot in 12:8 | Binds S*n* to a valid surface | 4 |
| `11` | `PROG` | First slot in 7:0, word count − 1 in 11:8 | Selects a program of 1 to 16 words and checks it | 1 |
| `12` | `UNI` | Uniform in 4:0. One argument: the value | Sets one uniform, U0–U27 | 1 |
| `13` | `UNIL` | Slot in 7:0. One argument: first uniform in 4:0, count − 1 in 11:8, first slot word in 19:16 | Loads 1 to 16 uniforms from consecutive words of a slot | 1 + n |
| `14` | `ROWTAB` | Binding in 2:0, enable in 8. One argument: first uniform in 4:0, words per row − 1 in 10:8 | Binds the per-row parameter table | 2 |
| `15` | `RTAB` | First slot in 7:0, table in 9:8 | Binds remap table T*n* to 256 bytes in four consecutive slots | 2 |

- A program of more than 8 words continues in the next slot.
- `UNIL` and `ROWTAB` must stay within one slot and within U0–U27.
- **Row tables.** The bound surface is in input TRAM. Its row y holds k words at
  `BASE + y × STRIDE`. While the table is enabled, a `DRAW` row at target row y runs with those k
  words in place of uniforms U*f* to U*f + k − 1*. The override lasts for that row only and does
  not change the CP's uniforms. Rows at or beyond the surface height use the uniforms unchanged.
  This replaces the V1 scene Copper: software compiles per-row changes into a table.

### Dispatch

| Op | Command | IMM and arguments | Effect |
| --- | --- | --- | --- |
| `20` | `DRAW` | Two arguments: signed X in 15:0 and Y in 31:16, then width in 15:0 and height in 31:16, each 1 to 4,096 | Runs the program over a rectangle of the band target |
| `21` | `DRAWD` | Sprite slot in 7:0 | Runs the program over a sprite descriptor's box |
| `22` | `BANDS` | Target surface slot in 4:0. One argument: band height h, 1 to 1,024 | Opens the band body |
| `23` | `ENDB` | 0 | Closes the band body and stores the band |

`DRAW` and `DRAWD` are valid only inside a band body, with a program selected whose surface and
table references are all bound as the
[pixel-processor ISA](pixel-processor-v1.md#validation) requires.

**`DRAWD`.** With sprite descriptor words `w0` to `w9`:

- If `w3` bit 0 (enable) is clear, nothing is drawn.
- U24 to U27 take `w0` to `w3`. If `w3` bit 1 (affine) is set, U18 to U21 take `w4` to `w7`.
  Otherwise they take the identity matrix `00010000, 0, 0, 00010000`.
- The rectangle is the V1 destination box: for a plain sprite
  `[X − PX, X − PX + 8W) × [Y − PY, Y − PY + 8H)`, and for an affine sprite the box of `w8` and
  `w9`. The CP does not apply V1's sprite budget or drop rule. That is a library contract.

**Cost of a draw.** Let R be the rows and G the pixel groups per row of the rectangle after it is
clipped to the target and to the current band. A group is four pixels at x ≡ 0 (mod 4), so for
clipped columns `[x0, x1)`, `G = floor((x1 − 1) / 4) − floor(x0 / 4) + 1`. With N the program's
word count and r its [fetch charge](pixel-processor-v1.md#fetch-charges):

```text
c = DRAW_BASE + R × (ROW_EDGES + t) + ceil(N × r × G × R / PP_CYCLES_PER_EDGE)
```

`t` is 1 while a row table is enabled and 0 otherwise. A disabled sprite, or a rectangle that
clips to nothing, costs `DRAW_BASE`.

### Transfers

| Op | Command | Source space | Destination space | Operation |
| --- | --- | --- | --- | --- |
| `30` | `LOAD` | VRAM | Input TRAM or map RAM | Copy |
| `31` | `STORE` | Any TRAM space | VRAM | Copy |
| `32` | `MOVE` | Any TRAM space | Any TRAM space | Copy |
| `33` | `COPY` | VRAM | VRAM | V1 copy |
| `34` | `KEY` | VRAM | VRAM | V1 colour-key copy |
| `35` | `FILL` | — | VRAM | V1 fill |
| `36` | `EXPAND` | VRAM, 1 bpp | VRAM | V1 expand |
| `37` | `LINE` | — | VRAM | V1 line |

IMM bits 7:0 name a transfer descriptor in a free slot. It keeps the word positions of the
[v11 queue descriptor](../devices/mmio-v11.md#queue):

| Word | Field |
| --- | --- |
| 0, 1 | Source and destination surface slots, 1 to 31. The source is zero for `FILL` and `LINE` |
| 2, 3 | SRC_XY and DST_XY: signed X in 15:0 and Y in 31:16, relative to each surface |
| 6 | SIZE: width in 15:0, height in 31:16 |
| 7 | COLOR, 0 to 255 |
| 8 | MODE, as `BLIT_MODE` of v11. `LOAD`, `STORE` and `MOVE` require logic mode 0 |
| 9 | END_XY, for `LINE` |
| 4, 5, 10–15 | Reserved, zero |

A transfer moves bytes and ignores the surfaces' pixel formats, except that `EXPAND` reads its
source as bits. Every operand is a surface with an extent, so the rules of the V1 Blitter apply
with each surface in the place of a framebuffer operand
([v5](../devices/mmio-v5.md#rectangle-resolution), [v11](../devices/mmio-v11.md)):

- the rectangle is clipped jointly to both surfaces, and a rectangle that clips to nothing is
  accepted and moves nothing;
- pixels, logic modes, key, expand and line results are V1's, byte for byte;
- two operands in one space whose retained byte intervals intersect are visited in the V1 address
  order when their strides are equal, and the transfer is invalid when they differ.

**Cost.** `c = 1 + BLIT_EDGES`, where `BLIT_EDGES` is the V1 duration of the same operation,
`32 + 8 × H + 2 × T` for the rectangle operations, with TRAM transfers counted like VRAM ones.
It is zero for an empty transfer. Each transfer also adds to the frame's `bytes`: the retained
bytes of each VRAM operand, with a destination counted twice in a logic mode, and for `LINE` the
pixels drawn.

### Sync

| Op | Command | Effect | c |
| --- | --- | --- | ---: |
| `40` | `FENCE` | All earlier work finishes before any later work starts. It changes no result | 1 |
| `41` | `SIGNAL` | Reserved. Invalid in v1: this version has no mid-frame signal | — |

Every opcode not listed is invalid.

## Bounds

Termination is guaranteed by construction, and the cap makes the pre-pass itself bounded.

- **Jumps and calls go forward.** A target at or below its own command is invalid. A routine can
  therefore call only later code, and recursion is impossible.
- **`CALL` depth** is at most 4. **`LOOP` depth** is at most 2, with a count of at most 255.
- **Balance.** `RET`, `ENDL` and `ENDB` need a matching opener. `RET` needs the loop depth its
  `CALL` had. `END` with a loop, a call or a band open is invalid. So is running past index 1,023.
- **Bands** do not nest, and `BANDS` needs empty loop and call stacks.
- **The command cap.** At most `COMMAND_CAP` = 4,096 commands are decoded per frame. Every decoded
  command counts, including skipped ones and every replay of a loop or band body.
- **The cost cap.** C may not exceed `FRAME_COST_MAX` = 16,000,000 edges, one second
  (*ruling C4*).

A list that breaks a bound is refused whole. It is never run in part.

## Band replay

Output TRAM holds two band buffers, so a target is rendered in bands. `BANDS` names a VRAM target
surface T of 8 bpp and at most 1,024 pixels wide, and a band height h. With `Wp` the width rounded
up to a multiple of 4, `Wp × h` must not exceed TRAM_OUTPUT_SIZE.

For each band b from 0 to `ceil(height / h) − 1`, covering target rows `[b × h, min((b + 1) × h, height))`:

1. The CP executes the band body, the commands between `BANDS` and `ENDB`, in order. Each `DRAW`
   and `DRAWD` is clipped to the band and draws into output buffer `b mod 2`. Pixel (x, y) of the
   target is byte `(y − b × h) × Wp + x` of that buffer.
2. At `ENDB` the band's rows are stored from the buffer to T, as a `STORE` of `width × rows`
   bytes. Then the next band starts at the first body command.

- **State carries through.** The body is executed, not expanded: state commands in the body run
  again in every band, and state left by one band is seen by the next.
- **The buffer is not cleared.** A band buffer holds what the band two before it left
  (*ruling C5*). A body draws a backdrop first, as V1's painter's order does.
- **The band height is architectural**, because the cost depends on it.

**Cost.** `BANDS` costs 1 per band. `ENDB` costs `BAND_STORE_BASE + 8 × rows` per band, and adds
`width × rows` to the frame's `bytes`.

## Validation

Validation is the pre-pass. It executes the list's control flow against the pending set, checks
every command as it would run, and sums the cost. It runs in the
[copy window](../devices/mmio-v14.md#bank-rotation-and-commit) of the COMMIT. Its outcome is a
pure function of the pending set and the machine parameters. It never depends on a front index,
on an upload or on VRAM contents.

The first failure in execution order ends the pre-pass. COMMIT_RESULT reports its code and the
word index of the command.

| Code | Name | Cause |
| ---: | --- | --- |
| 0 | — | Valid |
| 1 | ENCODING | Unknown opcode, wrong LEN, reserved bit set or a field out of range |
| 2 | TARGET | Jump or call not forward, a command or target past the bank, or the list runs off the end |
| 3 | NESTING | A depth limit, an unbalanced closer, `END` with something open, or a forbidden `SKIPZ` |
| 4 | CAP | More than `COMMAND_CAP` commands |
| 5 | DESCRIPTOR | A slot of the wrong class, a surface without VALID, or an invalid frame, surface, transfer or program word |
| 6 | BOUNDS | An extent outside its space or page, intersecting pages, or a band that does not fit |
| 7 | TRANSFER | A space the command does not allow, a front role as destination, or intersecting intervals with unequal strides |
| 8 | COST | C above `FRAME_COST_MAX` |
| 9 | STATE | A draw outside a band, without a program, or with an unbound reference |

The frame descriptor is checked first and reports index 0. Then every surface descriptor in slots
1–31 with VALID set is checked in slot order, whether or not the list names it, and a failure
also reports index 0. Each surface is checked whole, DESCRIPTOR before BOUNDS, before the next
one. A committed set therefore holds only well-formed valid surfaces, which keeps its
[reference mask](../devices/mmio-v14-upload.md#vram-pages-and-reference-masks) well defined.

## Sequential equivalence

**The rule.** The result of a frame is the result of executing its commands one at a time, in
the order the pre-pass visits them. The result is all of VRAM, all of TRAM including both output
buffers, and the display bindings. The C17 model executes exactly that way.

The hardware may overlap work, for example rendering band b + 1 while band b is stored. Its
scoreboard permits two operations to overlap only when, in every memory space, none of these
holds:

- the later operation reads a byte the earlier one writes;
- the later operation writes a byte the earlier one reads;
- both write the same byte.

Read and write sets are the retained byte intervals of each operand, as the V1 overlap test takes
them. The test is conservative, so an overlap the scoreboard allows can never change a result.
Overlap changes only how early the physical work finishes. It never changes the cost.

## Frame cost

The cost of a frame is additive (*ruling C6*):

```text
C = FRAME_BASE + Σ c + L_FRAME + ceil(bytes / R_MIN)
```

The sum runs over every decoded command. `bytes` is the total the transfers and band stores add.

| Constant | Value | Meaning |
| --- | ---: | --- |
| `FRAME_BASE` | 64 | Frame setup |
| `DRAW_BASE` | 4 | Per `DRAW` or `DRAWD` |
| `ROW_EDGES` | 2 | Row setup, including the affine multiplies |
| `PP_CYCLES_PER_EDGE` | 4 | Pixel-processor cycles charged per edge: a 64 MHz pixel clock |
| `BAND_STORE_BASE` | 32 | Per band store |
| `L_FRAME` | 4,096 | Latency allowance of the VRAM pool, once per frame |
| `R_MIN` | 8 | Guaranteed sustained VRAM rate in bytes per edge: 128 MB/s |

All seven are *provisional*. A change of any constant is a new version of this specification.

**The memory term** has a rate-latency form. `L_FRAME + bytes / R_MIN` bounds the time the VRAM
pool needs to move `bytes` when it guarantees a sustained rate `R_MIN` after at most `L_FRAME` of
stalls in total. Charging a worst-case latency to each burst instead would make every frame look
many frames long. The V1 Blitter formula inside each transfer's `c` is charged as well.

**Timing.** A frame that starts in the tick of vertical-blank edge `e_vb` completes in the tick of
edge `e_vb + C`. C is at least 4,161, so a frame never completes on its own start edge.

For example, one plain 640 × 480 background drawn by a two-word program in ten bands of 48 rows
costs 3,940 edges per band for the draw (4 + 48 × 2 + 2 × 1 × 160 × 48 / 4) and 416 for the store,
and moves 307,200 bytes, which adds 38,400. C is about 86,100 edges, a third of a frame interval.

**The timeline is a reading of C, not architecture.** Hosts can read C as a sequence of spans
through the [frame timeline](../abi/c-odin-v22.md#inspection) of ABI v22: `FRAME_BASE` at edge 0,
then each decoded command's `c` back to back in decode order, then the memory term as `L_FRAME`
followed by `ceil(bytes / R_MIN)`, the last span ending at C exactly. That order presents the
additive bound above and claims nothing about how hardware overlaps the work (*ruling C6* gives no
credit for overlap either). The frame still executes atomically at its start edge, no guest can
observe the timeline, and a later model may place work differently within the same C.

## Publication

A frame is published by the first vertical blank whose tick runs at or after its completion edge,
as the [vertical-blank steps](../devices/mmio-v14.md#vertical-blank-steps) state. That vertical
blank also starts the next frame. A frame is never published in part, and no vertical blank is a
deadline: a frame that costs more than one interval simply publishes later, on a vertical blank
that C fixes exactly.

## The guest clock-enable stall

The architecture fixes when work is complete. The hardware must have finished by then, and the
VRAM pool cannot be proven to. The stall is the designed mechanism that closes the gap, and it is
defined behaviour, not a fault.

- **The rule.** If physical work is not finished at its architectural edge, the guest clock
  enable is held low until it is. The whole guest machine is one clock-enable domain.
- **The stall points** are a frame's completion edge, a push the physical upload buffer cannot
  take, and an upload's drain-completion edge.
- **While stalled** no advancing edge occurs. The CPU, every device, the frame accumulator, the
  sound sample counter, the sequencer and REFRESH_AGE all hold. The scanout keeps showing the
  front pages, and the memory is refreshed physically.
- **Nothing guest-visible changes.** Every event stays on its edge. A stall costs wall-clock time
  and, if long, audible output starvation, which is a physical glitch.
- **The C17 model never stalls.** It has no physical work.
- **The counters** of stalls and stalled time are physical. They are on the host debug path and
  no guest register reads them.

The provisional constants are to be chosen so that stalls are rare on a qualified board.

## Rulings

| Ruling | Decision |
| --- | --- |
| C1 | The encodings, opcode numbers and descriptor layouts in this document. The descriptor bank has fixed slot classes: 0 frame, 1–31 surfaces, 32–255 free. Programs and remap tables live in descriptor slots so that COMMIT covers them |
| C2 | Displayed memory is modelled as two display pairs, raster and scene, with a front index each. Lists reach them through display roles, and a flip bit per pair selects what publication exchanges |
| C3 | CP state does not carry from one frame to the next |
| C4 | The limits: forward-only jumps and calls, call depth 4, loop depth 2 and count 255, 4,096 commands, and a cost cap of 16,000,000 edges |
| C5 | Band buffers are not cleared between bands, and a band is stored implicitly at `ENDB` |
| C6 | The cost model is additive and gives no credit for overlapped execution. Its constants are provisional |
| C7 | `ROWTAB` overrides uniforms per row. It replaces both the V1 scene Copper and a per-row fetch |
| C8 | Transfer operands are always surface descriptors, and all validation is static, so a transfer is refused at COMMIT and never at run time |
| C9 | The V1 sprite budget and drop rule are not hardware rules. libgfx applies them |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
