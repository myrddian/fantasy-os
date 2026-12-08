<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native ISA v3

Native ISA v3 is a superset of [v2](native-v2.md) and formalizes the trap delivery of [ADR 0011](../../docs/adr/0011-phase5c-kernel.md#native-isa-v3-trap-delivery). Everything in v2 still applies, except where this file amends it: opcodes 00–3B, trap reasons 1–11, interrupts, context registers, the memory layout and the scratchpad conventions. It runs on [CPU v1](../microarchitecture/processor-v1.md) with the ABI v7 `Memory_Error` vector. Opcode words with bits 31:8 nonzero enter vector 5 (reason 8), and an opcode above 3C faults `Dispatch_Missing`.

Clock counts are implementation-defined and not normative, as in v2.

## Opcodes

| Opcode | Assembly | Data stack | Effect |
| --- | --- | --- | --- |
| 3C | `SETTVEC` | frame handler → — | Set the trap frame and trap handler addresses |

`SETTVEC` pops handler (the top entry), then frame, into A19 and A18 with no check. It sets `FAULT_VECTOR` to 1 when handler is nonzero and to 0 when it is zero, so native-mode `Memory_Error` enters vector 7 exactly while a handler is set. A handler address of 0 means no handler, so a handler cannot sit at address 0. With fewer than two entries it traps with reason 1 and changes nothing. Neither address is readable by `RDCTX`.

## Trap reasons

Reasons 1–11 keep their v2 meaning. New:

| Reason | Meaning |
| --- | --- |
| 12 | Bus error: a native-mode `Memory_Error` while a handler is set (vector 7) |

## Trap frame

The frame is 76 bytes of RAM at the address in A18, which should be word aligned. Offsets are in bytes and every field is one word. The CPU writes offsets 0–48 on delivery. The kernel writes offsets 52–72, the trap stack, before it installs the frame, and writes 0 at offset 0 when it has consumed a delivered trap.

| Offset | Field | Written | Value |
| --- | --- | --- | --- |
| 0 | STATUS | CPU and kernel | 0 free, 1 busy |
| 4 | REASON | CPU | 1–12 |
| 8 | PC | CPU | The address of the trapping instruction's opcode (see below) |
| 12 | NPC | CPU | NPC at the trap |
| 16 | DSP | CPU | DSP at the trap |
| 20 | RSP | CPU | RSP at the trap |
| 24 | FP | CPU | FP (A12) |
| 28 | DS_LIMIT | CPU | DS_LIMIT |
| 32 | DS_BASE | CPU | DS_BASE |
| 36 | RS_LIMIT | CPU | RS_LIMIT |
| 40 | RS_BASE | CPU | RS_BASE |
| 44 | IE | CPU | IE at the trap, 0 or 1 |
| 48 | FAULT_ADDRESS | CPU | For reason 12, the bus address of the access that got ERROR (`FAULT_ADDRESS`). Otherwise 0 |
| 52 | DS_LIMIT | Kernel | The trap stack's data-stack limit |
| 56 | DS_BASE | Kernel | Its data-stack base |
| 60 | DSP | Kernel | Its DSP, normally equal to DS_BASE |
| 64 | RS_LIMIT | Kernel | The trap stack's return-stack limit |
| 68 | RS_BASE | Kernel | Its return-stack base |
| 72 | RSP | Kernel | Its RSP, normally equal to RS_BASE |

**PC.** For every reason except 8 and 10, PC is `IR_ADDRESS`, the address of the opcode the last NATIVE dispatch consumed, which is the instruction that was executing. Reasons 8 (a bad opcode word, vector 5) and 10 (an interrupt with no interrupt handler) do not consume the opcode, so PC is NPC, which still addresses it. For a reason 12 raised by a poisoned opcode word, PC is the previous instruction and FAULT_ADDRESS is the poisoned word's address.

## Trap delivery

Every trap with reason 1–12 runs the v3 delivery microcode. With A19 = 0 it halts with `TRAP n` (`Micro_Trap` with reason n), as v2 does. `FAULT_VECTOR` is then clear, so a bus error faults `Memory_Error` exactly as in v2 and reason 12 never arises. With A19 ≠ 0, in this order:

1. Read STATUS. If it is 1, halt with `TRAP n` for the new reason. This is a double fault: the frame keeps the first trap.
2. Set STATUS to 1 and write offsets 4–48.
3. Spill the data-stack buffer, as `SPILL` does, so the trapped stack's RAM image is complete.
4. Load the trap stack from offsets 64, 68, 72, 52, 56 and 60, in the task-switch order of [native ISA v2](native-v2.md#context-registers): RS_LIMIT, RS_BASE, RSP, then FP ← the new RS_BASE, then DS_LIMIT, DS_BASE and DSP last. The scratchpad copies A14–A17 follow.
5. Empty the micro-return stack, clear IE, set `FAULT_VECTOR` and set NPC ← A19. The handler's first instruction dispatches.

The handler starts with the trap stack's data stack, which is empty when offset 60 equals offset 56. IE is clear, so it is not interrupted until it enables interrupts. A trap inside an interrupt handler records IE = 0, the value vector 6 left.

**Bus errors during delivery.** `FAULT_VECTOR` is clear from step 1 until step 5. A bus error on a frame access or on the spill therefore stops the machine with `Memory_Error`, instead of entering vector 7 again. So does a frame address of 0x01000000 or above, or a misaligned one. So does a frame that starts below 0x01000000 but runs past the end of RAM: the first access beyond RAM fails, after STATUS was written 1 and every earlier frame word was stored, and the cleared `FAULT_VECTOR` stops the machine.

**Not resumable.** As ADR 0011 states, delivery is for killing or unwinding the task. Earlier microwords of the trapping instruction may already have taken effect, as in v2, and the v2 guarantees hold: operands stay, and a trap through vector 1 or 2 changes nothing. In v3 the microword that raises a trap commits its own effects, because the trap becomes a jump into the delivery microcode. The one such microword that changes architectural state is the depth check of `ROT`, which pops the top entry on a stack of one or two entries. The reason 1 stub pushes it back, so the frame, and the halted state without a handler, match v2. The stub relies on `ROT` keeping the depth in A5 and the popped entry in M5, and both sources say so.

**Micro-return stack.** A trap can be raised inside a microcode subroutine: reason 9, and reason 1 or 12 from the operand read, in `DIV`, `MOD`, `DIVU` and `MODU`. Step 5 also empties the micro-return stack with DEST `MRET_CLEAR` ([format v1](../microcode/format-v1.md#fault-vector-and-addresses-abi-v7)), so a delivered trap leaves no return entries and any number of traps can be delivered. A halt, with no handler or on a double fault, leaves the return depth as v2 does.

## Kernel protocol

- Before `SETTVEC`, the kernel writes the trap stack into offsets 52–72 and 0 into STATUS.
- In the handler it reads the frame, typically kills the task, writes 0 into STATUS and switches to another task as in native ISA v2 (`SPILL`, then the `WRCTX` sequence, then `IRET`). Until it frees the frame, any further trap halts the machine.
- The trap stack must not border a task's data stack, for the same reason as the kernel stack of the v2 task switch.

## Scratchpad conventions

The v2 conventions hold, with two more persistent words. Reset clears both, so a v3 program starts with no handler and `FAULT_VECTOR` clear.

| Word | Use |
| --- | --- |
| A18 | Trap frame address, initially 0 |
| A19 | Trap handler address, initially 0 (no handler) |

The delivery microcode uses the temporaries A10, M3, M4, M6 and M7.

## Native image

A C32N v3 image starts with `43 33 32 4e 03 00 00 00`. Its size limit, layout and loader checks are those of a v2 image. `load_native` installs the v3 microcode image, `microcode/native/stack-v3.uasm`, for it. That image assembles the same vector and handler sources as the v2 image, with the microassembler directive `.traps trap_` ([format v1](../microcode/format-v1.md#microassembler)), which turns each `TRAP n` into a jump to the delivery stub `trap_n` in `trap.uasm`. Vectors 1–5 therefore deliver too, and micro-address 7 jumps to the reason 12 stub. The v1 and v2 images are unchanged.

**Assembly.** A source whose first directive is `.version 3` assembles to a v3 image. It accepts everything a `.version 2` source does, plus `SETTVEC`. `SETTVEC` in a v1 or v2 source is an error. The disassembler prints `.version 3` first for a v3 image.

Superseded by [native ISA v4](native-v4.md), which takes its reset layout from the RAM size.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
