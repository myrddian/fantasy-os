# CONS-32 peripherals v11

Peripherals v11 extends [v10](mmio-v10.md) with Blitter v2 ([ADR 0031](../../docs/adr/0031-blitter-v2.md)): a second video register page and destination logic modes. Later tasks of the ADR add expand, line, the queue, the Copper targets and raster regions to this document. This revision defines the register page, BLIT_MODE and the logic modes, and everything else keeps its v10 contract, including every v5 Blitter rule that this document does not change.

## The register page

The video registers grow into `F005C100–F005C1FF`, because `F005C000–F005C0FF` is full. The page takes aligned full-word accesses and follows the access rules of the [v4 video registers](mmio-v4.md). The page at `F005C200–F005C2FF` is reserved for raster regions. Every offset in `100–1FF` without an entry below is unmapped and returns ERROR in both profiles, as do offsets from `200` up until a later task maps them.

| Offset | Name | Access | Reset | Meaning |
| --- | --- | --- | --- | --- |
| `100` | BLIT_MODE | R/W | 0 | See below |

A read returns the value last written. The [Blitter](mmio-v5.md#blitter) reads BLIT_MODE at START and keeps the logic mode with the admitted operation, so a write while a blit runs affects only the next START.

## BLIT_MODE

| Bits | Field |
| --- | --- |
| 1:0 | Destination logic: 0 replace, 1 XOR, 2 AND, 3 OR |
| 7:2 | Reserved, written as zero |
| 15:8 | Expansion background colour. Used by the expand operation of a later task. Stored and otherwise ignored here |
| 16 | Expansion background transparent. Stored and otherwise ignored here |
| 31:17 | Reserved, written as zero |

A write with any reserved bit set changes nothing and is refused as shown under [Refusals](#refusals).

## Logic modes

**The stage.** Every byte a blit writes passes through the logic stage together with the byte already in the destination. This covers the bytes of copy, of fill and of colour-key copy that are written, which excludes those that the key skips. With old byte `d` and incoming byte `s`:

| Mode | Written byte |
| --- | --- |
| 0 replace | `s` |
| 1 XOR | `d ^ s` |
| 2 AND | `d & s` |
| 3 OR | `d \| s` |

Fill's incoming byte is BLIT_COLOR. Colour-key copy tests the incoming byte against BLIT_COLOR before the stage, as in v5.

**Overlap.** The v5 ordering rule for one surface decides which bytes are processed first, so the result is as if every source byte were read from the pre-START source and every destination byte from the pre-START destination. For a copy within one surface, each destination byte is therefore `d ^ s` with both taken before the blit. XOR applied twice with the same copy restores the destination when the source and destination rectangles are disjoint, and it does not in general when they intersect.

**Replace.** Mode 0 is the v5 behaviour exactly, in pixels and in BLIT_EDGES. Bits 15:8 and 16 never change a copy, fill or key copy.

**Timing.** A mode other than replace reads each destination transfer before it writes it, so the transfer rule of [v5](mmio-v5.md#admission-and-timing) counts every destination transfer twice and a source transfer once. With `T` the total:

```text
BLIT_EDGES = 32 + 8 × H + 2 × T
```

For example, a 64 × 64 copy from scratch with stride 64 into a draw page has 2,048 transfers per operand. In replace mode `T` is 4,096 and BLIT_EDGES is 8,736. In XOR mode `T` is 6,144 and BLIT_EDGES is 12,832. A 64 × 64 fill has 2,048 destination transfers, so BLIT_EDGES is 4,640 in replace mode and 8,736 in XOR mode. Colour-key copy counts every destination transfer, skipped bytes included, as in v5.

The longest blit is now a full 1024 × 768 copy or fill in a logic mode, at most 2,365,472 edges (32 + 8 × 768 + 2 × 3 × 393,216). The v10 interrupt latency bound grows with it, and software that must bound the latency splits a blit into bands.

## Refusals

Under the native v5.1 profile these rows extend the [v7 refusal table](mmio-v7.md), as ruling G-R1 of the glyph plan and [ADR 0031](../../docs/adr/0031-blitter-v2.md) require. The legacy profile observes ERROR on each.

| Device and rejection condition | Reason |
| --- | --- |
| BLIT_MODE access with a proper partial lane mask | Width |
| BLIT_MODE write with any of bits 7:2 or 31:17 set | Value |

BLIT_MODE is read and write, so no Direction refusal applies to it. Offsets in the page that have no entry are unmapped and return ERROR in both profiles.

## Reset and device state

Reset clears BLIT_MODE. The device state array does not grow: BLIT_MODE occupies video word 41, which was previously reserved and zero. The admitted operation's logic mode travels in bits 5:4 of the internal active-command word, beside the operation in bits 2:0 and the colour in bits 15:8, so that a snapshot taken during a blit can check BLIT_EDGES. State validation refuses a stored BLIT_MODE that a bus write would refuse, and an active blit whose stored BLIT_EDGES does not equal the cost of its operation and mode. Snapshots and the C and Odin ABI keep their v14 and ABI 17 contracts in this revision, and the format that carries BLIT_MODE is defined with the rest of Blitter v2.
