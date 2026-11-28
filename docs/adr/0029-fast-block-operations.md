# 0029 · Fast block operations and rectangle transfers

**Status:** Proposed. The owner chose on 2026-11-29 to make the block operations useful before the GUI depends on them, and to drive the work by measured clock edges. Items marked *ruling* were decided by the writer and are open to the owner's correction.

## Context

[ADR 0021](0021-microcoded-block-operations.md) added MOVEW, MOVEB, FILLW, FILLB and OUTW, and [native ISA v6](../../spec/isa/native-v6.md) keeps them at `3E–42`. They are used by libc `memcpy`, `memmove` and `memset`, LIBGFX uploads, LIBSND and Lisp sequences. They are slow:

| Operation, RAM to RAM | 1 unit | 32 units | Each further unit |
| --- | ---: | ---: | ---: |
| MOVEW forward | 118 | 924 | about 26 |
| FILLW | 90 | 741 | about 21 |

Of a MOVEW's 26 edges per word, 6 are the bus read and write. The rest is microcode:

- **Progress after every unit.** After each unit the loop writes the count and both pointers back to the data stack, so a fault shows the exact unit.
- **Address steps through M4.** Each step goes through a temporary, even when the step is the constant 4.
- **Refusal checks.** Two refusal-check microwords follow every access, even for plain RAM.
- **A shared helper.** One step routine serves all five operations and both directions.

The machine runs at 16 MHz, so a frame is 266,666 edges. The GUI needs to move pixels from RAM surfaces to the framebuffer, which the Blitter cannot read ([ADR 0028](0028-gui-session-support.md)). The emulator also has little headroom. [ADR 0025](0025-emulator-realtime.md) measured 23 to 24 guest MHz headless on the M1 Max reference, against a 16 MHz real-time target, so wasted guest edges cost host time as well.

## Decision

### 1. Faster loops for the five operations

The opcodes, operands, results and chunking of MOVEW, MOVEB, FILLW, FILLB and OUTW stay as they are. The microcode changes:

- **Specialised loops.** Each operation and direction has its own loop, and constant steps are added directly.
- **A RAM-only path.** When both ranges are in RAM, the loop skips the per-access refusal checks, because RAM never refuses. Any device address takes the checked path.
- **Progress written back less often.** It is written only at the end of each chunk, on a device refusal, and at completion.

**What a fault shows** (*ruling*):

- **A conventional bus error or a hard fault inside a chunk.** The data stack holds the operands as they were at the start of that chunk, and the fault address latch (ABI v7) names the failing access. Faulting tasks are killed, so nothing has ever resumed from the exact unit.
- **A flagged device refusal.** It still returns the exact count outstanding, as today.

**Snapshots.** A snapshot taken inside a chunk still replays exactly, because the in-flight scratchpads are part of the CPU block.

**Chunk length.** It stays at 32 units for MOVEW and MOVEB, and may grow to 64 for fills if the faster loop keeps the longest uninterruptible span under the current 937 edges (*ruling*).

### 2. Rectangle operations

Three new stock opcodes take one operand, the address of a word-aligned descriptor in RAM. Each returns 0 when done, or the positive count of units still outstanding after a flagged refusal.

| Opcode | Name | Effect |
| --- | --- | --- |
| `46` | MOVER | Copies a rectangle |
| `47` | FILLR | Fills a rectangle with a byte value |
| `48` | MOVEK | Copies a rectangle, skipping source bytes equal to the key |

The descriptor is 8 words:

| Word | Field |
| --- | --- |
| 0 | Destination address of the next unit |
| 1 | Source address of the next unit, or the fill value for FILLR |
| 2 | Destination stride in bytes |
| 3 | Source stride in bytes (ignored by FILLR) |
| 4 | Width in bytes |
| 5 | Rows remaining |
| 6 | Bytes done in the current row, written by the operation |
| 7 | Key byte for MOVEK, in bits 7:0 |

**How a rectangle is transferred.**

- **Word path.** MOVER and FILLR use word transfers when both addresses, both strides and the width are multiples of 4. Otherwise they use bytes. MOVEK always works in bytes.
- **Progress.** At the end of each chunk the operation writes words 0, 1, 5 and 6 back, and re-dispatches as the line-copy operations do. A chunk is 32 transfers, or 64 bytes for MOVEK.
- **Interrupts.** A task switch needs only the descriptor and the operand on the stack.

**Validation.** It happens once, before any transfer, and uses trap 15 as the block operations do:

- every row of both rectangles stays inside RAM, or inside one device window;
- no row overlaps the live data-stack homes or the current opcode word;
- overlapping source and destination rectangles are refused.

  The GUI never needs an overlapping rectangle copy (*ruling*). Scrolling uses MOVEW, which handles overlap.

**Opcodes.** `46–48` leave the custom no-operand range of ISA v6. That range becomes `44` and `49–FD`.

### 3. Where the change lands

- **Version.** It amends native ISA v6 in place rather than adding v7 (*ruling*). v6 is still Proposed, and the owner has ruled out compatibility with old ISA versions for now. The edge tables in the spec are replaced with the new measurements.
- **Compiler.** It gains `__builtin_mover`, `__builtin_fillr` and `__builtin_movek`, each taking the descriptor's address.
- **Callers.** Programs call these only through a small arch header, `system/include/cons32_block.h`, with plain C functions such as `cons32_copy_rect`. GUI code stays free of ISA details. libc's crossover points are measured again.

### 4. Measuring while tuning

Timing is measured during development, not checked as validation (owner, 2026-11-29). Validation tests check only behaviour: results, faults, interrupts and snapshots.

- **`make bench-blocks`** is a development tool, never part of `make test` or `make test-all`. For each operation it reports:
  - guest edges for one unit, and per further unit, both from RAM to RAM and from RAM to the 1024 × 768 draw page;
  - host wall time per MiB moved, on the same headless machine loop that `test-emulator-performance` uses;
  - each number against its target below.
- **The exact edge checks move out of validation.** Today they sit in `tests/integration/native-blocks.sh`, which `make test` runs; they move into the bench.
- **The spec's edge tables** are refreshed from the bench whenever the microcode changes them.

**Targets.** These guide the work. If one is out of reach, the measured numbers and the reason go into this ADR.

| Measure | Today | Baseline | Target |
| --- | ---: | ---: | ---: |
| MOVEW, each further word, RAM to RAM | about 26 | 26.00 | ≤ 9 |
| MOVEW, each further word, RAM to draw page | about 27 | 26.00 | ≤ 10 |
| FILLW, each further word | about 21 | 21.00 | ≤ 5 |
| MOVEW, 1 unit, including dispatch | 118 | 118 | ≤ 70 |
| MOVER, 320 × 240 bytes, RAM to draw page | about 520,000 as row MOVEWs | no MOVER yet | ≤ 200,000 |
| MOVEK, each further byte, RAM to draw page | none | no MOVEK yet | ≤ 10 |
| Longest span without an interrupt point | 937 | 937 | ≤ 937 |
| `test-emulator-performance` guest MHz | 23.42 duel, 24.21 panel | 38.85 duel, 39.92 panel | no lower |

**Baseline** (Task 1, `make bench-blocks` and `make test-emulator-performance` run alone on the owner's Mac, 2026-11-29, before any microcode change).

- The per-word figures are the edges inside a 32-unit chunk, `(edges for 32 units − edges for 2) / 30`. Over a 4,096-unit block, which adds one chunk re-dispatch every 32 units, the averages are 29.26 (MOVEW RAM to RAM), 29.13 (to the draw page) and 23.54 (FILLW).
- MOVEW 1, 2, 32 and 33 units, RAM to RAM, are 118, 144, 924 and 937 + 118 edges. The bench reproduces the exact table the old `measure_block` checked for MOVEW, MOVEB, FILLW, FILLB and OUTW.
- Host time per MiB moved, 4,096 units, the headless batched loop (these depend on the machine; compare runs on the same one): MOVEW RAM to RAM 176 ms, to the draw page 172 ms; MOVEB RAM 650 ms, draw page 676 ms; FILLW RAM 140 ms, draw page 141 ms; FILLB RAM 554 ms, draw page 559 ms; OUTW 169 ms.
- The guest MHz rose from the "Today" column because it was measured at an earlier, slower host load; treat the Baseline column as the reference for later tasks.

## Consequences

- **Bulk work speeds up without source changes.** Everything that calls `memcpy`, `memmove` or `memset` gets faster: libc, Lisp, the consoles, LIBGFX uploads and the GUI's pause save.
- **The CPU becomes a blitter that can read RAM.** Pixel panes, icons and sprites can be drawn from RAM onto the framebuffer, which makes a Blitter change optional rather than required.
- **A hard fault reports less.** It no longer gives the exact unit, but the fault address does.
- **The microcode grows** by a few hundred microwords in a 4,096-word control store.

## Open items

- Whether the Blitter should still gain a RAM source once these numbers are measured.
- Glyph expansion (1 bit to 8 bits) belongs to the text-in-graphics ADR that follows.
