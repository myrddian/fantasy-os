<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics pixel-processor ISA v1

**Status:** Draft. It specifies the pixel processors of
[ADR 0038](../../docs/adr/0038-graphics-v2-contract.md) and is written ahead of its implementation.
Items marked *ruling* were decided by the writer and are listed under [Rulings](#rulings).

The pixel processors (PP) are four SIMD lanes that share one instruction stream. They are
programmable from this first version. A program is a short straight-line kernel that runs once
per group of four output pixels. Each program word issues two slots together: a **FETCH** slot
that samples TRAM, and an **ALU** slot that computes and writes. The fused fetches `TILE` and `SPR`
reproduce the V1 background and sprite rules of the
[graphics design](../../docs/superpowers/specs/2026-11-26-graphics-design.md) exactly, so V1 scenes
come out byte for byte.

The [command-list ISA](command-list-v1.md) selects programs, binds surfaces and uniforms, and
dispatches rectangles. This document defines what a program computes and what it is charged.

## Lanes and groups

- **Output.** A draw writes 8-bit pixels into the current output band buffer. Coordinates (x, y)
  are pixels of the band target surface.
- **Groups.** Group g of a row holds the pixels x = 4g to 4g + 3. Lane k handles x = 4g + k. One
  run of the program covers one group, and its writes form one 32-bit write with byte enables.
- **Active lanes.** A lane is *active* when its pixel lies inside the draw's rectangle after
  clipping to the target and the band. An inactive lane writes nothing, and nothing it computes
  is observable.
- **Independence.** A lane's result depends only on its own (x, y), the uniforms, the bound
  surfaces and tables, and the output byte at its own pixel. No state passes between lanes,
  groups or rows, so the order in which groups run cannot change a result.

## Lane state

| State | Width | At the start of each group |
| --- | --- | --- |
| R0–R7 | 32 bits each | Zero |
| P, the predicate | 1 bit | Set |
| AX, AY, the affine accumulators | 52 bits each, signed | The exact numerators for the lane's pixel ([below](#affine-accumulators)) |
| x, y, the lane coordinate | — | The lane's pixel |

Registers start from zero in every group (*ruling P1*). A program is therefore a pure function of
its inputs, and the hardware may pipeline groups freely.

**Uniforms.** U0–U31 are shared by all lanes and are constant during a row. The command processor
sets them. U0–U15 are general. U16–U27 are the sampling parameters below.

## Program words

A program is N words, 1 to 16. Word j is two consecutive 32-bit descriptor-bank words: the FETCH
slot first, then the ALU slot. Word j of a program whose first slot is p is in slot `p + j / 8`,
at slot words `2 × (j mod 8)` and `2 × (j mod 8) + 1`.

**Programs are straight-line.** There is no branch, jump, loop or call, and every word runs in
every group. Conditional effects use the predicate: compares set P, `SEL` chooses by P, and `OUT`
writes only where P is set. N is therefore a static property of the program, and so is its cost.

**Within a word the FETCH slot takes effect first.** The ALU slot of the same word sees the
fetched value. A `REG` coordinate reads its registers as they were before the word.

## FETCH slot

| Bits | Field |
| --- | --- |
| 31:28 | FOP |
| 27:25 | rd: the destination register |
| 24:23 | CM, the coordinate mode: 0 `LIN`, 1 `AFF`, 2 `REG` |
| 22:20 | s: the surface binding that holds the texels |
| 19:17 | m: the surface binding that holds the map, for `TILE` |
| 16:14, 13:11 | ru, rv: the coordinate registers, for `REG` |
| 10:0 | Reserved, zero |

| FOP | Name | Result in rd |
| ---: | --- | --- |
| 0 | `NOP` | Nothing. Every other field is zero |
| 1 | `TEX` | A texel of surface s |
| 2 | `TILE` | A fused tilemap sample: map m, tileset s |
| 3 | `SPR` | A fused sprite sample: tileset s |
| 4 | `DST` | The byte now in the output buffer at the lane's pixel, zero-extended |
| 5–15 | — | Invalid |

A fetch never changes P. A sample that the rules below call *transparent* returns zero. Fields a
fetch does not use are zero. `TILE` and `SPR` accept `LIN` and `AFF` only.

### Sampling parameters

| Uniform | Name | Contents |
| --- | --- | --- |
| U16 | SCROLL | X in bits 15:0, Y in bits 31:16, unsigned |
| U17 | LAYER | The V1 background control word. Used: map width code in 5:4, map height code in 7:6, tile base block in 10:8, wrap in 13. A width or height code is 0, 1 or 2 for 32, 64 or 128 tiles. Other bits are ignored |
| U18–U21 | PA, PB, PC, PD | Signed 16.16 matrix. The frame-start value is the identity |
| U22, U23 | REF_X, REF_Y | Signed 16.16 reference point |
| U24 | Sprite word 0 | X in bits 15:0, Y in bits 31:16, signed |
| U25 | Sprite word 1 | PX in bits 15:0, PY in bits 31:16, signed |
| U26 | Sprite word 2 | Tile base in 12:0, W − 1 in 21:16, H − 1 in 29:24 |
| U27 | Sprite word 3 | Horizontal flip in bit 2, vertical flip in bit 3, palette bank in 11:8. Other bits are ignored |

`DRAWD` loads U24–U27 and the matrix from a sprite descriptor.

### Coordinates

A fetch samples the source point (sx, sy). `floor_div` rounds toward negative infinity.

| CM | `TEX` and `TILE` | `SPR` |
| --- | --- | --- |
| `LIN` | `sx = x + SCROLL_X`, `sy = y + SCROLL_Y` | `sx = PX + (x − X)`, `sy = PY + (y − Y)` |
| `AFF` | `sx = floor_div(AX, 2^17)`, `sy = floor_div(AY, 2^17)` | The same |
| `REG` | `sx = R[ru]`, `sy = R[rv]`, signed. `TEX` only | — |

### Affine accumulators

V1 defines the affine sample by an exact formula. For a background:

```text
sx = floor_div(2 × REF_X + PA × (2x + 1) + PB × (2y + 1), 2^17)
sy = floor_div(2 × REF_Y + PC × (2x + 1) + PD × (2y + 1), 2^17)
```

and for a sprite, with `ux = x − X` and `uy = y − Y`:

```text
sx = floor_div(PX × 2^17 + PA × (2ux + 1) + PB × (2uy + 1), 2^17)
sy = floor_div(PY × 2^17 + PC × (2ux + 1) + PD × (2uy + 1), 2^17)
```

**AX and AY hold the whole numerators.** For the lane's pixel, AX is the numerator of sx and AY
the numerator of sy, in the background form for `TEX` and `TILE` and in the sprite form for `SPR`.
That is the architectural definition, and it makes every `AFF` sample equal to V1's, bit for bit.

**The hardware reaches the same values by addition.** Row setup computes the numerators for lane
0 of the row's first group, using the multiplies once. From there every step is an exact integer
add:

| Step | AX | AY |
| --- | --- | --- |
| Lane k from lane 0 | `+ 2k × PA` | `+ 2k × PC` |
| The next group | `+ 8 × PA` | `+ 8 × PC` |
| The next row | `+ 2 × PB` | `+ 2 × PD` |

Because no step rounds, the accumulated value equals the formula at every pixel, provided the
accumulator cannot overflow. It cannot:

- a matrix entry is below 2^31 in magnitude;
- a target is at most 1,024 wide and 4,096 high, and a sprite position is a signed 16-bit value,
  so `2x + 1`, `2y + 1`, `2ux + 1` and `2uy + 1` are below 2^17 in magnitude;
- each product is therefore below 2^48, and the two products together below 2^49;
- `2 × REF` and `PX × 2^17` are at most 2^32 in magnitude.

Every numerator is below 2^50 in magnitude, which a 52-bit signed accumulator holds with a bit to
spare. This is V1's own bound: "Products stay below 2^50".

When a row table overrides the matrix or the reference point, row setup uses that row's values.
A plain sprite drawn by an `AFF` program gets the identity matrix from `DRAWD`, and the sprite
formula then gives `sx = PX + ux`, the `LIN` result.

### TEX

`TEX` reads surface s, which is in input TRAM at 4 or 8 bpp.

- With the surface's wrap bit set, sx and sy are reduced modulo its width and height into the
  non-negative range. Otherwise a point outside `[0, width) × [0, height)` is transparent.
- At 8 bpp the result is the byte at `BASE + sy × STRIDE + sx`.
- At 4 bpp it is a nibble of the byte at `BASE + sy × STRIDE + sx / 2`: the low nibble for even sx
  and the high nibble for odd sx, as in a V1 tile.

### TILE

`TILE` is the V1 background sample. The map m is a surface in map RAM, and the tileset s is a
4 bpp surface in input TRAM. With `mw` and `mh` the map size in tiles from LAYER:

1. **Wrap.** With `LIN`, `sx = sx mod (8 × mw)` and `sy = sy mod (8 × mh)`: a text layer always
   wraps. With `AFF` and the LAYER wrap bit set, sx and sy are reduced modulo the map's pixel size
   into the non-negative range. With `AFF` and the wrap bit clear, a point outside the map is
   transparent.
2. **Map entry.** The entry is the little-endian 16-bit value at
   `map.BASE + 2 × ((sy / 8) × mw + sx / 8)`. Bits 9:0 are the tile index, bit 10 the horizontal
   flip, bit 11 the vertical flip and bits 15:12 the palette bank b.
3. **Tile.** `t = (1024 × block + (entry & 3FF)) mod 8192`.
4. **Texel.** With `tx = sx mod 8` and `ty = sy mod 8`, a horizontal flip replaces tx with
   `7 − tx` and a vertical flip replaces ty with `7 − ty`. The nibble n is in the byte at
   `set.BASE + 32 × t + 4 × ty + tx / 2`, low for even tx and high for odd tx.
5. **Result.** Zero when n is zero. Otherwise `16 × b + n`, the scene palette index.

### SPR

`SPR` is the V1 sprite sample. The tileset s is a 4 bpp surface in input TRAM. With W and H the
sprite size in tiles from U26:

1. A point outside `[0, 8W) × [0, 8H)` is transparent.
2. A horizontal flip replaces sx with `8W − 1 − sx`, and a vertical flip replaces sy with
   `8H − 1 − sy`.
3. `t = (base + (sy / 8) × W + sx / 8) mod 8192`.
4. The nibble n is in the byte at `set.BASE + 32 × t + 4 × (sy mod 8) + (sx mod 8) / 2`, low for
   an even column and high for an odd one.
5. The result is zero when n is zero. Otherwise `16 × bank + n`.

### Residency

V1 held 8,192 tiles. TRAM holds what software loaded. A map entry or a tile whose bytes lie
outside the extent of its bound surface is transparent (*ruling P2*). A program whose tiles and
maps are all resident therefore matches V1 exactly, and a missing tile shows as a hole, never as
other memory.

## ALU slot

| Bits | Field |
| --- | --- |
| 31:26 | AOP |
| 25:23 | rd |
| 22:20 | ra |
| 19 | I: operand b is the immediate |
| 18:16 | rb, when I is clear |
| 15:0 | The immediate, zero-extended, when I is set |

The operand `a` is R[ra]. The operand `b` is R[rb], or the immediate. A field an operation does
not use is zero.

| AOP | Name | Effect |
| ---: | --- | --- |
| `00` | `NOP` | Nothing |
| `01`, `02` | `ADD`, `SUB` | `rd = a + b`, `rd = a − b`, modulo 2^32 |
| `03`, `04`, `05` | `AND`, `OR`, `XOR` | Bitwise |
| `06`, `07`, `08` | `SHL`, `SHR`, `SAR` | Shift a by `b & 31`: left, logical right, arithmetic right |
| `09` | `MUL16` | `rd = (a & FFFF) × (b & FFFF)` |
| `0A`, `0B` | `MIN`, `MAX` | Signed |
| `0C` | `SEL` | `rd = P ? a : b` |
| `0D`, `0E`, `0F` | `CMPEQ`, `CMPLT`, `CMPGE` | `P = (a == b)`, `P = (a < b)`, `P = (a ≥ b)`, the last two signed |
| `10` | `KEY` | `P = (a ≠ b)` |
| `11` | `BANK` | `rd = (a == 0) ? 0 : 16 × (b & 15) + a`: the V1 palette-bank rule |
| `12` | `REMAP` | `rd =` byte `a & FF` of remap table `b`, zero-extended. I is set and b is 0 to 3 |
| `13` | `LDI` | `rd =` the immediate. I is set |
| `14` | `LDU` | `rd = U[b]`. I is set and b is 0 to 27 |
| `15`, `16` | `LDX`, `LDY` | `rd = x`, `rd = y` |
| `17` | `OUT` | Writes the low byte of a to the lane's pixel, where P is set and the lane is active |
| `18`–`3F` | — | Invalid |

A program may contain several `OUT`s. The last one that writes a pixel decides it. Byte i of
remap table T*n* is byte `i mod 64` of slot `q + i / 64`, where q is the first slot `RTAB` bound,
and the bytes of a slot are in little-endian word order.

## Fetch charges

Each fetch has a fixed architectural charge in PP cycles per group. It depends on the operation
and its coordinate mode, and never on the data, so the C17 model needs no memory timing.

| Fetch | Charge | Reasoning |
| --- | ---: | --- |
| `NOP`, `DST` | 1 | No TRAM read, or one aligned read of the output group |
| `TEX`, `TILE` or `SPR` with `LIN` | 1 | The four lanes read adjacent texels: 4 pixels per cycle |
| `TEX` or `SPR` with `AFF` | 2 | Four independent reads: 2 pixels per cycle |
| `TILE` with `AFF` | 2 | The map read and the texel read are both independent, and come from separate memories |
| `TEX` with `REG` | 2 | Four independent reads |

**The charge r of a program** is the largest charge among its words. A group costs `N × r` PP
cycles, which the [draw cost](command-list-v1.md#dispatch) converts to edges. The hardware may
serve a fetch faster than its charge. It is never slower: physical bank conflicts are inside the
charge.

| Program | N | r | Cycles per group |
| --- | ---: | ---: | ---: |
| Plain tile background | 2 | 1 | 2 |
| Plain sprite | 2 | 1 | 2 |
| Affine background | 2 | 2 | 4 |
| Affine sprite | 2 | 2 | 4 |
| Affine sprite with a remap effect | 3 | 2 | 6 |

At four PP cycles per edge the first two cost what V1 charged a background, 8 samples per edge,
and the affine programs cost what V1 charged a sprite, 4 samples per edge.

## Validation

A program is checked by the [pre-pass](command-list-v1.md#validation), in two places.

**At `PROG`**, code 5 (DESCRIPTOR):

- N is 1 to 16 and the program fits in slots 32 to 255;
- every FOP and AOP is defined, and every unused or reserved field is zero;
- CM is 0, 1 or 2, and `REG` appears only with `TEX`;
- `REMAP`, `LDI` and `LDU` have I set and an immediate in range.

**At each `DRAW` or `DRAWD`**, code 9 (STATE):

- the s of every `TEX` is bound to an input-TRAM surface of 4 or 8 bpp;
- the s of every `TILE` and `SPR` is bound to an input-TRAM surface of 4 bpp;
- the m of every `TILE` is bound to a map-RAM surface;
- every table a `REMAP` names is bound.

## V1 equivalence

These programs, with the V1 registers and descriptors loaded into the uniforms, give V1's pixels.
Registers and bindings are examples.

| V1 layer | Word 0: FETCH / ALU | Word 1: FETCH / ALU |
| --- | --- | --- |
| BG0, or BG1 without affine | `TILE R0, S1, S0` with `LIN` / `KEY R0, 0` | `NOP` / `OUT R0` |
| BG1 with affine | `TILE R0, S1, S0` with `AFF` / `KEY R0, 0` | `NOP` / `OUT R0` |
| Plain sprite | `SPR R0, S0` with `LIN` / `KEY R0, 0` | `NOP` / `OUT R0` |
| Affine sprite | `SPR R0, S0` with `AFF` / `KEY R0, 0` | `NOP` / `OUT R0` |
| Backdrop | `NOP` / `LDI R0, colour` | `NOP` / `OUT R0` |

- **Priority** is V1's painter's order, issued by the list: the backdrop, then for priority 3
  down to 0, BG1, BG0 and that priority's sprites from the highest index to the lowest.
- **Transparency** is index 0: `KEY R0, 0` clears P, and `OUT` then leaves the pixel below.
- **The sprite budget** and its drop rule are applied by libgfx before it builds the list.
- **The differential oracle.** The V1 renderer stays in the repository as the reference. A V2
  engine is correct when these programs reproduce its scenes byte for byte.

## Rulings

| Ruling | Decision |
| --- | --- |
| P1 | The encodings in this document. Registers are zero and P is set at the start of every group, and no state passes between groups |
| P2 | A tile or map entry outside its bound surface is transparent. Tile indices keep V1's modulo 8,192 before that test |
| P3 | `LIN`, `AFF` and `REG` are coordinate modes of a fetch, not separate fetch operations, so the V1 programs stay at two words. The fused fetches return the finished palette index, bank included |
| P4 | A fetch returns zero for a transparent sample and never changes P |
| P5 | The charge of a program is its word count times its largest fetch charge. The charge for an affine fetch that shares a bank with a `LOAD` is dropped, because the additive cost model never overlaps them |
| P6 | `MUL16`, `SAR`, `LDX`, `LDY`, `LDU` and `LDI` are part of v1. A per-row fetch and a priority-tagged `OUTP` are not: `ROWTAB` and painter's order cover them |
| P7 | The PP output is 8 bpp, and fetch surfaces are 4 or 8 bpp, in this version |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
