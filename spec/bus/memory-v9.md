<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v9

**Status:** Draft. It specifies the bus side of [ADR 0038](../../docs/adr/0038-graphics-v2-contract.md)
and is written ahead of its implementation. Items marked *ruling* were decided by the writer and are
listed under [Rulings](#rulings).

Bus memory v9 replaces the address map of [v5](memory-v5.md) to [v8](memory-v8.md) and adds one
timing rule, memory refresh. The transaction protocol, byte lanes, response encoding and refusal
codes of [v6](memory-v6.md) carry forward. So do the edge phases, issue priority and sequencer rules
of [v8](memory-v8.md), except where this document changes them. The CPU remains the only bus master.
[Peripherals v14](../devices/mmio-v14.md) specifies the devices behind the new ranges.

## Applicability

This version is the bus contract of a machine configured with the **V2 graphics device**. Until the
cut-over in [ADR 0038 §7](../../docs/adr/0038-graphics-v2-contract.md#7-software-owner), a machine
configured with the V1 device keeps [bus memory v8](memory-v8.md) unchanged. The selection is fixed
per machine, as described in [peripherals v14](../devices/mmio-v14.md#device-selection). After the
cut-over, this version is the only bus contract.

## Two memory pools

The machine has two memory pools. No transaction crosses from one to the other.

| Pool | Holds | Reached by | Timing |
| --- | --- | --- | --- |
| CPU pool | Main RAM and the sound device's private sample RAM | The CPU transaction latch, which the sequencer channels share, and the sound device's own sample reads | Exact: every access takes a fixed number of edges |
| VRAM pool | Every raster page, scene page, surface, tileset, map and staging area | The graphics engines and the scanout only | Elastic: bounded by the architectural cost model of the [command-list ISA](../graphics/command-list-v1.md#frame-cost) |

- **No CPU address reaches VRAM.** VRAM has its own byte address space, `00000000` to
  `VRAM_SIZE − 1`, which appears only in graphics descriptors and upload registers. It is not part
  of the map below.
- **No CPU address reaches TRAM**, the graphics engines' local memory.
- **The sound device's sample reads** use the CPU pool through their own port and never occupy the
  transaction latch. They have no effect on any rule in this document.
- **Data moves from RAM to VRAM** only through the [upload window](../devices/mmio-v14-upload.md),
  which the CPU fills with ordinary writes. Nothing moves from VRAM to RAM in this version.

## Address map

| Address range | Contents | Permissions | Wait edges before READY | Access edges |
| --- | --- | --- | --- | --- |
| `00000000` to `RAM_SIZE − 1` | RAM (CPU pool) | Read and write | 1 | 3 |
| `RAM_SIZE` to `EFFFFFFF` | Unmapped | None | 0, returns ERROR | 2 |
| `F0000000–F004AFFF` | **Retired.** Was the legacy 640 × 480 framebuffer | None | 0, returns ERROR | 2 |
| `F004B000–F005FFFF` | [Memory-mapped devices](../devices/mmio-v14.md), at their existing addresses | Per device | 0 | 2 |
| `F0100000–F024FFFF` | **Retired.** Was the 1024 × 768 framebuffer, tile RAM and both maps | None | 0, returns ERROR | 2 |
| `F0250000–F02BFFFF` | [Graphics block-RAM window](#graphics-block-ram-window) | Per region | 1 | 3 |
| `F02C0000–F02FFFFF` | Unmapped | None | 0, returns ERROR | 2 |
| `FFFE0000–FFFFFFFF` | 128 KiB ROM | Read | 2 | 4 |
| All other addresses | Unmapped | None | 0, returns ERROR | 2 |

`RAM_SIZE` and the RAM rules are those of [v5](memory-v5.md#ram-size). A retired range answers as
any unmapped address does: ERROR on the first response edge, in both profiles, for every lane mask
(*ruling R1*).

### Graphics block-RAM window

The large graphics window of v3 to v8, `F0100000–F02FFFFF`, is retired. What remains is a smaller
window of block-RAM regions. Each keeps the one wait edge the old window had, so the timing of
every access that survives from v8 is unchanged (*ruling R2*).

| Range | Bytes | Contents | Change from v8 |
| --- | ---: | --- | --- |
| `F0250000–F0251FFF` | 8,192 | Unmapped | **Retired.** Was the sprite table. Sprite descriptors live in the descriptor bank |
| `F0252000–F02523FF` | 1,024 | Scene palette, working copy | Kept |
| `F0254000–F0257FFF` | 16,384 | Scene Copper banks 0 and 1 | Kept as memory. They have no device function in [peripherals v14](../devices/mmio-v14.md#v1-registers) |
| `F0258000–F025BFFF` | 16,384 | Display Copper banks 0 and 1 | Kept |
| `F0260000–F0263FFF` | 16,384 | **Descriptor bank**, working copy: 256 slots of 16 words | New |
| `F0264000–F0264FFF` | 4,096 | **Command-list bank**, working copy: 1,024 words | New |
| `F0270000–F027FFFF` | 65,536 | **Upload window**, write-only | New. Replaces the first part of graphics scratch |
| `F02A0000–F02ABFFF` | 49,152 | Glyph map | Kept |
| `F02B0000–F02B7FFF` | 32,768 | Glyph RAM | Kept |

Every other address in the window is unmapped and returns ERROR with the window's v8 gap timing.
That includes `F0252400–F0253FFF`, `F025C000–F025FFFF`, `F0265000–F026FFFF`,
`F0280000–F029FFFF`, `F02AC000–F02AFFFF` and `F02B8000–F02BFFFF`. Graphics scratch,
`F0260000–F029FFFF` in v4 to v8, is retired with the rest of CPU-mapped VRAM, and three of the new
regions reuse part of its range.

- **The kept regions** follow their existing rules: four byte lanes, the active-bank Copper lock
  with its Locked refusal, and no lock on the glyph memories.
- **The two bank regions** are the CPU's view of the working copies described in
  [peripherals v14](../devices/mmio-v14.md#bank-rotation-and-commit). They are read and write,
  support the four byte lanes and are never refused. During a commit's copy window an access takes
  **two** wait edges instead of one, as that section specifies.
- **The upload window** accepts aligned full-word writes only. The address within the window is
  ignored: every accepted write appends one word to the upload FIFO
  ([upload window](../devices/mmio-v14-upload.md)).

### What leaves the CPU map

| v8 range | Contents | Where it goes |
| --- | --- | --- |
| `F0000000–F004AFFF` | Legacy 640 × 480 framebuffer | A raster page in VRAM |
| `F0100000–F01BFFFF` | 1024 × 768 framebuffer and its private pages | Raster pages in VRAM |
| `F0200000–F024FFFF` | Tile RAM and both maps | Surfaces in VRAM, made resident in TRAM by `LOAD` |
| `F0250000–F0251FFF` | Sprite table | Sprite-format slots of the descriptor bank |
| `F0260000–F029FFFF` | Graphics scratch | Surfaces in VRAM. Blitter descriptors move to the descriptor bank |

The fast 640 × 480 raster range had no wait edge. No range in v9 has that property outside the
device registers.

## CPU-pool timing

The CPU-pool contract is unchanged. A RAM access takes three counted edges: issue and latch, one
wait, ready ([processor v1](../microarchitecture/processor-v1.md#bus-unit-and-timing)). A native
prefetch stream still moves one word every two edges. The controller behind the pool is closed-page
and clocked at an integer multiple of the guest clock, so no access depends on an earlier one, and
the C17 model keeps no row or page state.

The pool's clock, 96 MHz or 128 MHz, is a board decision that ADR 0038 leaves open. It is not
guest-visible and does not appear in this specification.

## Refresh

Dynamic memory must be refreshed, and a refresh does not fit beside an access inside the three-edge
window. Refresh is therefore an architectural event with an exact rule. The C17 model implements
the rule as written, so a replay places every refresh on the same edge as the hardware.

**State.** `REFRESH_AGE` is an unsigned count of advancing edges since the last refresh edge. Cold
initialization and reset set it to zero. It is architectural state and belongs in a snapshot.

**Constants** (*ruling R3*, provisional until the board is measured):

| Constant | Value | Meaning |
| --- | ---: | --- |
| `REFRESH_MIN` | 64 | A refresh is not issued sooner than this many edges after the last |
| `REFRESH_DEADLINE` | 112 | From this age on, a refresh takes the first edge whose latch is free |

**The rule.** It is evaluated in phase 4 of every advancing edge E of the
[v8 edge phases](memory-v8.md#edge-phases), before any issue is chosen. Let `a` be `REFRESH_AGE`
plus one, the age that E would have.

1. **E is bus-free** when all of these hold after phases 1 to 3 of E:
   - no access was physically presented on E, by the CPU or by a sequencer channel;
   - the physical latch is free;
   - no request of issue classes 1 to 6 of [v8](memory-v8.md#issue-priority) is eligible on E.

   This is the BUS_FREE condition of [ADR 0032](../../docs/adr/0032-sequencer.md), on which only a
   normal sequencer request (class 7) could otherwise issue.
2. **A free refresh.** If `a ≥ REFRESH_MIN` and E is bus-free, E is a *refresh edge*.
3. **A forced refresh.** If `a ≥ REFRESH_DEADLINE` and the physical latch is free in phase 4 of E,
   E is a refresh edge whether or not a request is eligible. When a request of any class was
   eligible, E is the *stall edge*.
4. **On a refresh edge** phase 4 latches nothing, for every issue class, and `REFRESH_AGE` becomes
   zero. On every other advancing edge `REFRESH_AGE` becomes `a`.

**What a refresh edge changes.** Only the issue step of that one edge.

- Phases 1, 2, 3 and 5 run as on any edge. A transaction that completes on E completes normally,
  the CPU executes, and the peripherals tick.
- A request denied by a refresh edge is unissued, exactly as a CPU issue displaced by a guaranteed
  sequencer access is in v8. It competes again on E + 1 under the normal priority order, and its
  access then takes its normal three edges. So RAM timing stays "issue and latch, one wait, ready",
  and the stall edge delays the issue by one edge.
- A normal sequencer request displaced by a free refresh is not charged a grant.
- A refresh edge is a counted, advancing edge. The clock counter, the frame accumulator and every
  device advance on it.

**Bounds.**

- Two refresh edges are at least `REFRESH_MIN` edges apart, so the rule costs any requester at most
  one edge in any 64.
- The longest access in v9 holds the latch for three presented edges: a ROM read, or a bank access
  during a copy window. A forced refresh therefore happens by age 115 at the latest. That is
  7.19 µs at 16 MHz, inside the 7.81 µs (125 edges) that 8,192 rows per 64 ms allow.
- No v9 endpoint holds READY low beyond two wait edges. A later endpoint that does must restate
  this bound.

**Service proof.** A forced refresh adds at most one edge to each row of the
[v8 service proof](memory-v8.md#service-proof), and only one refresh can fall inside any path
shorter than `REFRESH_MIN`. The verified paths grow from four and seven edges to at most five and
eight. The public bound of 12 advancing edges is unchanged.

**Edges that do not advance.** A halted or faulted machine, and a machine held by the
[guest clock-enable stall](../graphics/command-list-v1.md#the-guest-clock-enable-stall), counts no
edges, so `REFRESH_AGE` does not move. The hardware keeps the memory refreshed from its own clock
during those periods. That refresh is physical only and is not modelled.

## Retired: the certified graphics retry

The [certified graphics retry](memory-v8.md#certified-graphics-retry) of v8 existed because a CPU
access could meet a Blitter operand lock on CPU-mapped graphics memory. No such memory remains.

- No v9 endpoint returns LOCK_WAIT. The response `0000000200000000` is reserved.
- Issue class 1, the forced CPU retry, never has a candidate. Classes 2 to 7 keep their order.
- The rows of the service proof that mention a lockable access or a CPU retry no longer occur. The
  other rows stand, with the refresh allowance above.
- A sequencer access never receives the terminal LOCKED refusal for a Blitter lock. Copper bank
  locks keep their v8 behaviour.

## Rulings

| Ruling | Decision |
| --- | --- |
| R1 | A retired range is plain unmapped space: ERROR on the first response edge. It is not a refusal and has no special code |
| R2 | The block-RAM regions that stay mapped keep their v8 addresses and their one wait edge. The new bank and upload regions take the same timing. A zero-wait alias is not offered |
| R3 | `REFRESH_MIN` is 64 and `REFRESH_DEADLINE` is 112, both provisional. A forced refresh denies every issue class for one edge, including the guaranteed sequencer classes |
| R4 | The descriptor bank is 16 KiB (256 slots) at `F0260000` and the list bank 4 KiB at `F0264000`. The old sprite-table range `F0250000–F0251FFF` is unmapped, and the sprite table's contents move into the descriptor bank |
| R5 | The upload window is a 64 KiB write-only range at `F0270000` whose address bits are ignored, so block-store instructions that advance their destination can fill it |
| R6 | The certified graphics retry and LOCK_WAIT are retired, because no CPU-mapped surface can hold a Blitter lock |
| R7 | `REFRESH_AGE` is architectural state. Refresh issued while the guest clock does not advance is physical and unmodelled |
| R8 | The two-pool timing, including the refresh rule, applies only to V2-configured machines until the cut-over. V1 machines keep v8 timing |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
