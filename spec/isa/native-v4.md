<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native ISA v4

Native ISA v4 is [v3](native-v3.md) with the power-on layout of [ADR 0016](../../docs/adr/0016-memory-layout.md#native-isa-v4): the stacks sit at the top of RAM, wherever that is, and the pair heap starts empty. Opcodes 00–3C, trap reasons 1–12, trap delivery, interrupts, context registers and the scratchpad conventions are those of v3 and v2, except where this file amends them. It runs on [CPU v1](../microarchitecture/processor-v1.md) with the ABI v7 `Memory_Error` vector, on RAM of any size that [bus memory v5](../bus/memory-v5.md) allows.

Clock counts are implementation-defined and not normative, as in v2 and v3.

## Memory layout

Let `T` be the RAM size, which the reset microcode reads from `RAM_SIZE` at `F005D000` ([peripherals v6](../devices/mmio-v6.md)) with one bus read. On the reference board `T` is `01000000`.

| Region | Inclusive byte addresses | Use |
| --- | --- | --- |
| Code, data, then heap | `00000000` to `T − 200001h` | The image loads at zero. The heap starts at the image end and grows up. It is managed by the runtime and not by microcode |
| Data stack | `T − 200000h` to `T − 100001h` | Empty SP at `T − 100000h`, DS_LIMIT `T − 200000h`, DS_BASE `T − 100000h` |
| Return and frame stack | `T − 100000h` to `T − 1` | Empty RP at `T`, RS_LIMIT `T − 100000h`, RS_BASE `T` |

At init the v4 layout sets these words:

| Register | Value |
| --- | --- |
| DS_LIMIT | `T − 200000h` |
| DS_BASE, DSP | `T − 100000h` |
| RS_LIMIT | `T − 100000h` |
| RS_BASE, RSP, FP (A12) | `T` |
| A3, A7, A9, M9 | `T − 200000h`, all equal |

A14–A17 copy DS_LIMIT, DS_BASE, RS_LIMIT and RS_BASE, as in v2. The constants A4, M2 and M10–M15 are those of v2. A18, A19 and the handler address A13 start at 0, as in v3.

| T | DS_LIMIT | DSP | RS_LIMIT | RSP |
| --- | --- | --- | --- | --- |
| 16 MiB, `01000000` | `00E00000` | `00F00000` | `00F00000` | `01000000` |
| 32 MiB, `02000000` | `01E00000` | `01F00000` | `01F00000` | `02000000` |

**The pair heap is empty.** HP, the heap start and the heap end are equal, so the first `CONS` traps with reason 5 and `CAR` and `CDR` trap with reason 6 for every pointer. No v4 instruction sets the pair heap. That is a later ISA addition for the Lisp runtime.

**Layout selection.** As in v2, the layout is chosen by microcode image, not by a value the host writes. `microcode/native/stack-v4.uasm` is the v3 image with its own reset init, `init-v4.uasm`, which reads `RAM_SIZE` and computes the table. The init uses A5 and M1 as temporaries and leaves M0 all ones, as the v2 init does.

**Trap delivery.** The v3 rules hold with `T` in place of `01000000`: a frame address at or above `T` and below the device window, or a frame that runs past `T`, gets ERROR from the bus and stops the machine with `Memory_Error`.

## Native image

A C32N v4 image starts with `43 33 32 4e 04 00 00 00`. It holds code and data mixed, loads at zero and must end at or below `T − 200000h`, so it holds 1 to `(T − 200000h) / 4` words. The loader checks the header, a whole number of words and that limit, as it checks a v2 image against 12 MiB. An image that does not fit fails to load with a message that names its size and the size the RAM leaves, for example `the C32N v4 image holds 14680068 bytes but 16 MiB of RAM leaves 14680064 bytes below the stacks`. The machine is then unchanged. `load_native` installs the v4 microcode image, clears RAM, writes the image at zero and starts at NPC 0.

**Assembly.** A source whose first directive is `.version 4` assembles to a v4 image. It accepts exactly what a `.version 3` source does, and the assembler keeps the 12 MiB code limit of v2. The disassembler prints `.version 4` first for a v4 image.

**Compiler.** `cons32cc --isa=4` writes v4 images ([C builtins](../lang/c-builtins-v1.md#target-options)). The compiler cannot know the board's RAM, so its own limit stays `00C00000`, and the loader enforces `T − 200000h`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
