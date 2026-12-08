<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native ISA v2

Native ISA v2 is a superset of [v1](native-v1.md) and formalizes [ADR 0010](../../docs/adr/0010-phase5a-platform-and-compiler.md). Opcodes 00–17 keep their v1 encoding, stack effect and traps. Everything in v1 about words, little-endian encoding, operand words, alignment, raw 0 or 1 comparisons, tagged pairs and the assembly syntax still applies, except where this file amends it. Stack descriptions list the top item on the right. All new instructions run in the native microprogram on [CPU v1](../microarchitecture/processor-v1.md). Opcode words with bits 31:8 nonzero enter vector 5 (reason 8). An opcode above 3B faults through its unset dispatch entry (`Dispatch_Missing`).

Clock counts of the new instructions are implementation-defined and not normative, except for the interrupt rules below.

## Opcodes

| Opcode | Assembly | Data stack | Effect |
| --- | --- | --- | --- |
| 18 | `LOADB` | addr → byte | Read the byte at addr, zero-extended |
| 19 | `LOADBS` | addr → byte | Read the byte at addr, sign-extended from bit 7 |
| 1A | `STOREB` | value addr → — | Write the low 8 bits of value to addr |
| 1B | `LOADH` | addr → half | Read the little-endian halfword at addr, zero-extended |
| 1C | `LOADHS` | addr → half | The same, sign-extended from bit 15 |
| 1D | `STOREH` | value addr → — | Write the low 16 bits of value to addr, little-endian |
| 1E | `SHL` | x n → r | Shift x left by n bits 4:0, filling zeros |
| 1F | `SHR` | x n → r | Logical shift right by n bits 4:0 |
| 20 | `SAR` | x n → r | Arithmetic shift right by n bits 4:0 |
| 21 | `MUL` | x y → r | Low 32 bits of x × y |
| 22 | `DIV` | x y → q | Signed quotient |
| 23 | `MOD` | x y → r | Signed remainder |
| 24 | `DIVU` | x y → q | Unsigned quotient |
| 25 | `MODU` | x y → r | Unsigned remainder |
| 26 | `NEG` | x → r | Two's complement negation, `0 − x` |
| 27 | `NOT` | x → r | Bitwise complement of all 32 bits (not boolean) |
| 28 | `LT` | x y → r | 1 if x < y signed, else 0 |
| 29 | `GT` | x y → r | 1 if x > y signed, else 0 |
| 2A | `LE` | x y → r | 1 if x ≤ y signed, else 0 |
| 2B | `OVER` | x y → x y x | Copy the second entry to the top |
| 2C | `ROT` | a b c → b c a | Rotate the third entry to the top |
| 2D | `PICK n` | … → … x | Push the entry n below the top. `PICK 0` is `DUP`, `PICK 1` is `OVER` |
| 2E | `CALLI` | addr → — | Push the address after the opcode to the return stack, transfer to addr |
| 2F | `JMPI` | addr → — | Transfer to addr |
| 30 | `ENTER n` | — | Build a frame (see below) |
| 31 | `LEAVE` | — | Discard the frame (see below) |
| 32 | `LDL n` | → word | Push the word at FP + n |
| 33 | `STL n` | word → — | Write word to FP + n |
| 34 | `LEAL n` | → addr | Push FP + n |
| 35 | `EI` | — | Set IE to 1 |
| 36 | `DI` | — | Set IE to 0 |
| 37 | `IRET` | — | Pop NPC from the return stack, set IE to 1 |
| 38 | `SETIVEC` | addr → — | Set the interrupt handler address |
| 39 | `RDCTX n` | → value | Push a context register |
| 3A | `WRCTX n` | value → — | Pop a value into a context register |
| 3B | `SPILL` | — | Write the data-stack buffer to RAM |

`PICK`, `ENTER`, `LDL`, `STL`, `LEAL`, `RDCTX` and `WRCTX` take one operand word, read in full like v1's `LIT`. `n` in `PICK` and `ENTER` is unsigned. In `LDL`, `STL` and `LEAL` it is a signed two's complement byte offset. Every other opcode has no operand word.

## Trap reasons

Reasons 1–8 keep their v1 meaning. New:

| Reason | Meaning |
| --- | --- |
| 9 | Divide by zero (DIV, MOD, DIVU, MODU) |
| 10 | Interrupt taken with no handler set: vector 6 entered while the handler address is 0 |
| 11 | Invalid RDCTX or WRCTX code (above 7) |

As in v1, a fault stops the machine at the faulting microinstruction and earlier microinstructions of the native instruction may already have taken effect. These guarantees hold for the new instructions, and tests rely only on them:

- **Operands stay.** A trap on a binary operation, on `PICK`, `OVER`, `ROT`, a load or a store leaves the instruction's operands on the data stack, as in v1. An operation that traps through hardware vector 1 or 2 changes nothing.
- The stack checks come before every other check: underflow (reason 1), then overflow of a push (reason 2), then the instruction's own trap. The one exception is `RDCTX` and `WRCTX`: an invalid code traps with reason 11 before any stack check (see [context registers](#context-registers)).
- After a trap, NPC and the prefetch state are not specified beyond halting.

## Memory access

The bus has word transactions with byte-lane enables for writes only. A load reads the whole aligned word that contains addr, and the microcode selects the byte or halfword from it. A store writes only its lanes. So:

- Byte and halfword access is meaningful for RAM, ROM reads and the device buffer windows that have byte lanes: the framebuffer, palette, text RAM, font RAM and the disk sector buffer.
- A byte or halfword **store** to a device register faults `Memory_Error`, because a register accepts only a full-word write.
- A byte or halfword **load** of a device register is that register's full-word read, including any read effect such as removing an input event, and returns the selected bytes. The CPU cannot tell a register from a window, so this is not a fault. Programs use `LOAD` for registers.
- A write to ROM, or any access to an unmapped address, faults `Memory_Error`.

Halfwords are little-endian: the byte at addr is bits 7:0. A halfword access requires an even address, which is always inside one aligned word. **A halfword access at an odd address faults `Memory_Error` and changes no memory.** The microcode implements this by issuing a word access to the unaligned address, which the bus answers with ERROR (see [bus memory v2](../bus/memory-v2.md)), so no new trap reason exists. `LOADH` and `LOADHS` are one word load of the containing word. `STOREH` is two byte stores, the low byte first. An even address cannot fail after the first byte succeeded, so no half-written halfword appears. Word `LOAD` and `STORE` keep their v1 alignment rules.

Stack coherence applies to every access exactly as in processor v1: a byte or halfword access into the home of an on-chip data-stack entry writes the stack back first.

## Arithmetic and comparison

- Shift counts are bits 4:0 of the second operand, so a shift by 32 is a shift by 0.
- `DIV` and `MOD` truncate toward zero. The remainder has the sign of the dividend, so `x = (x DIV y) × y + (x MOD y)`. `−7 DIV 2` is `−3` and `−7 MOD 2` is `−1`.
- `INT_MIN DIV −1` is `INT_MIN`, which is `80000000`, and `INT_MIN MOD −1` is 0. Neither traps.
- A zero divisor traps with reason 9 in all four divide instructions. The operands stay on the stack.
- `DIVU` and `MODU` treat both operands as unsigned.
- `LT`, `GT` and `LE` are signed. The unsigned compare remains `ULT`.

## Stack shuffles

`OVER` and `ROT` need two and three entries, and `PICK n` needs `n + 1`, otherwise they trap with reason 1. They then need room to push, otherwise reason 2 (`ROT` pushes no net entry and cannot overflow). `PICK` compares n against the depth before it computes any address, so an n of 2^30 or more traps with reason 1.

## Calls and frames

`CALLI` pops addr, pushes the address of the word after `CALLI` to the return stack, and sets NPC to addr. `JMPI` pops addr and sets NPC. A misaligned or unmapped target faults `Memory_Error` when the opcode word is consumed. The return stack overflow rule of `CALL` applies to `CALLI`: a push at RS_LIMIT traps with reason 4.

A frame is built on the return stack, below the return address pushed by `CALL` or `CALLI`.

- **ENTER n.** Let m be n rounded up to a multiple of 4. It requires `RSP − 4 − m ≥ RS_LIMIT`, evaluated without wrap-around, and an n above `FFFFFFFC` fails. On failure it traps with reason 4 and changes nothing. Otherwise it pushes the old FP to the return stack (RSP ← RSP − 4, then the word is written at RSP), sets FP ← RSP, then RSP ← RSP − m. A frame may reach exactly RS_LIMIT.
- **LEAVE.** It requires FP < RS_BASE, otherwise traps with reason 3 and changes nothing. Then RSP ← FP, and FP ← the word popped from the return stack (RSP ← RSP + 4). Because the pop reads the slot at the old FP, a frame always unwinds to the state before its ENTER. The microcode reads the saved FP from address FP before it changes RSP or FP, so a word-misaligned FP faults `Memory_Error` with RSP and FP unchanged. LEAVE therefore changes nothing on any trap or fault.
- **Initial FP.** Reset leaves FP at RS_BASE, the empty return stack, so `LEAVE` with no frame traps with reason 3.
- **Layout.** At FP is the saved FP. At FP + 4 is the return address of the call that preceded `ENTER` (when it was entered by `CALL`). Locals occupy `FP − m` through `FP − 1`, so local offsets are negative: a first word local is at `FP − 4`. Arguments arrive on the data stack and the callee stores them into its frame with `STL`.
- **LDL, STL, LEAL.** The address is `FP + n` modulo 2^32. `LDL` and `STL` access it as a word with v1's alignment rule. They apply no range check beyond the bus, so an offset outside the frame addresses whatever lies there. `LEAL` makes no memory access and yields a real RAM address that `LOADB`, `LOAD` and the others accept. All three trap with reason 1 or 2 on data stack underflow or overflow.

`RS_LIMIT` guards the whole return stack, calls, frames and interrupt entry alike.

## Interrupts

The CPU takes an interrupt only between native instructions ([processor v1](../microarchitecture/processor-v1.md#interrupt-input-abi-v6)). The native-level view:

- **Entry.** At the boundary where `IRQ` and `IE` are both set, the instruction at NPC does not start and hardware clears IE. The vector 6 microcode then does the following, in this order:
  1. If the handler address in A13 is 0, trap with reason 10. IE stays cleared and NPC addresses the interrupted opcode.
  2. Push NPC, the address of the interrupted instruction, to the return stack. A push at RS_LIMIT traps with reason 4.
  3. Set NPC to the handler address and dispatch the first handler instruction.
- **Handler.** It runs on the interrupted task's stacks with IE clear. It must leave the data stack balanced and restore anything it changes. It acknowledges its source at the interrupt controller. `EI` inside a handler allows nesting, which is the handler's responsibility.
- **IRET.** It pops the saved NPC from the return stack (an empty return stack traps with reason 3 and changes nothing), sets IE to 1 and continues at that address. IE is set before the next boundary check, so a still-pending enabled source interrupts again before the interrupted instruction runs. A handler that does not acknowledge its source therefore never lets the task progress.
- **EI and DI.** IE changes before the next boundary check. After `EI`, an interrupt can be taken before the next instruction, and after `DI` none can. An interrupt entered while the instruction at NPC is a `HALT` is taken, and `IRET` returns to the `HALT`.
- **SETIVEC.** It stores the popped address in A13 with no check. A handler address of 0 is the same as no handler, so a handler cannot sit at address 0. The address is not readable by RDCTX.
- **Transparency.** Between two native instructions the only live microcode state is the set of persistent scratchpad words in the [conventions](#scratchpad-conventions) below. Flags, the micro-return stack and every other scratchpad word are temporaries within one instruction. Interrupt entry changes none of the persistent words except through its return-stack push and, from native v6, by clearing A51, so an interrupted rectangle operation restarts from its descriptor ([native v6](native-v6.md#rectangle-operations)). An interrupted program therefore resumes exactly where it was.

## Context registers

`RDCTX n` pushes a register and `WRCTX n` pops a value into it. A code above 7 traps with reason 11, before any stack check, and changes nothing.

| Code | Register | `RDCTX` pushes | `WRCTX` sets |
| --- | --- | --- | --- |
| 0 | DSP | DSP before the instruction | DSP to the value |
| 1 | RSP | RSP | RSP |
| 2 | DS_LIMIT | DS_LIMIT | DS_LIMIT |
| 3 | DS_BASE | DS_BASE | DS_BASE |
| 4 | RS_LIMIT | RS_LIMIT | RS_LIMIT |
| 5 | RS_BASE | RS_BASE | RS_BASE |
| 6 | FP | FP (A12) | FP |
| 7 | IE | 0 or 1 | IE from bit 0 |

- `RDCTX 0` pushes the value DSP had before the push. For `WRCTX 0` the final DSP is the written value, not that value plus 4.
- Writing DSP or DS_BASE discards every on-chip data-stack entry without writing it back. A kernel executes `SPILL` before either write so the old stack's RAM image is valid.
- `WRCTX 3` first pops its operand, which adds 4 to DSP, and then writes DS_BASE. So after it DSP is 4 more than before the instruction, as for any instruction that pops one word, and the depth is measured from the new base. The on-chip entries discarded are those left after the pop.
- `WRCTX 2` changes DS_LIMIT only. The pair heap end (A9 and M9), which init set equal to the initial DS_LIMIT, does not change, so CONS still traps at the old end.
- Values are not validated. A DSP, RSP or FP that is misaligned or outside its limits gives unspecified but contained faulting behavior: a reason 1–4 trap, `Memory_Error`, or wrong data. Only the kernel writes these, with one exception: the prologue of a compiled variadic function moves RSP down within its own return stack with `WRCTX 1`, after checking the new value against RS_LIMIT ([C calling convention v1](../abi/c-calling-v1.md#variadic-functions)).
- A task switch is: `SPILL`, `RDCTX` the old task's registers into its control block, `WRCTX` the new task's values in the order below, then `IRET`. Each value is pushed (by `LIT` or `LOAD`) just before its `WRCTX`, so the instructions between writes use one data-stack entry. The order is: RS_LIMIT (4), RS_BASE (5), RSP (1), FP (6), DS_LIMIT (2), DS_BASE (3), and DSP (0) last. The return-stack registers come first because nothing after them calls or returns before `IRET`, which pops the new task's saved NPC from its return stack. DSP comes last because every push after it lands on the new stack. After the DS_LIMIT and DS_BASE writes, the kernel's remaining pushes are checked against the new limit and their depth is `(new DS_BASE − DSP) / 4` modulo 2^32, so the kernel's data stack must not border the new task's: its DSP must differ from the new DS_LIMIT and from the new DS_BASE. IE is not written: `IRET` sets it.

`SPILL` writes every on-chip data-stack entry to its home address and drops them from the chip. DSP and the logical stack are unchanged. On an empty stack it does nothing visible. The microcode uses a `LOAD` of the home address of TOS, which triggers the coherence write-back.

## Scratchpad conventions

The frame pointer and the handler address are microcode conventions, not CPU state. Reset clears scratchpads and the v2 microprogram's init then sets these persistent words. Microcode changes them only as the instructions above describe.

| Word | Use |
| --- | --- |
| A0 | Zero, never written |
| A3 | Pair heap cursor HP |
| A4 | The constant 4 |
| A7 | Pair heap start |
| A9 | Pair heap end, the initial DS_LIMIT. `WRCTX 2` does not change it |
| A12 | FP, initially RS_BASE |
| A13 | Interrupt handler address, initially 0 |
| A14, A15, A16, A17 | Copies of DS_LIMIT, DS_BASE, RS_LIMIT and RS_BASE, which the hardware has as destinations but not as M sources. Init and `WRCTX` write each register and its copy together |
| A51 | Native v6 only: the rectangle continuation marker ([native v6](native-v6.md#rectangle-operations)). Zero, or `D + 24` from a rectangle chunk end to its redispatch. Custom microcode leaves it zero |
| M2 | The constant 2 |
| M9 | Pair heap end, equal to A9 |
| M10, M11, M12, M13, M14, M15 | The constants `80000000`, 24, 16, 8, 31 and 3, for sign flips and shift counts |

Every other scratchpad word is a temporary. The v2 microcode uses A5, A6, A8, A10, A11, M0, M1 and M3–M8 within one instruction. A v1 image keeps the v1 conventions, A3, A4, A7, A9, M2 and M9.

## Memory layout

The v1 layout is that of [native v1](native-v1.md#calling-convention). The v2 layout:

| Region | Inclusive byte addresses | Use |
| --- | --- | --- |
| Code, data, then heap | `00000000–00BFFFFF` | The image loads at zero. The heap starts at the image end and grows up. It is managed by the runtime and not by microcode |
| Pair heap | `00C00000–00DFFFFF` | Two-word cells, allocated upward. HP in A3 |
| Data stack | `00E00000–00EFFFFF` | Empty SP at `00F00000`, DS_LIMIT `00E00000`, DS_BASE `00F00000` |
| Return and frame stack | `00F00000–00FFFFFF` | Empty RP at `01000000`, RS_LIMIT `00F00000`, RS_BASE `01000000` |

At init, the v2 layout sets A3 = A7 = `00C00000`, A9 = M9 = `00E00000`, FP = `01000000` and the stack registers of the table. A CONS in the v2 layout traps with reason 5 when the pair heap is exhausted at `00DFFFFF`, as v1 does at its end. The v1 layout is unchanged.

**Layout selection.** The layout is chosen by microcode image, not by a value the host writes. The build assembles two native microcode images from shared sources with the microassembler's `.include`: `microcode/native/stack.uasm` (v1 layout) and `microcode/native/stack-v2.uasm` (v2 layout). They share vectors 0–5 and the v1 handlers. Each has its own reset init, which sets the layout and the scratchpad conventions. `load_native` installs the image that matches the C32N header version. The v1 image is the v1 microprogram unchanged: it has dispatch entries only for opcodes 00–17 and HALT at vector 6, so a v1 program that writes a higher opcode into its own code faults `Dispatch_Missing` as before. The v2 image adds the v2 handlers and vector 6.

## Native image

A C32N v2 image starts with `43 33 32 4e 02 00 00 00` and holds 1 to 3,145,728 words (12 MiB, the code region) loaded contiguously from zero. The rest of RAM is cleared. Version 1 images keep the v1 header, size limit of 262,144 words, validation and layout. A version 1 image may contain only opcodes 00–17, and the loader rejects higher opcodes as it rejected them before, so v1 programs and their snapshots behave as before.

A version 2 image holds code and data mixed, so the loader cannot tell instruction words from data. It checks only the header, a size that is a whole number of words, and the word limit. It checks no encodings or branch targets. A bad opcode, operand or target faults when executed. Source tools validate source instead.

**Assembly.** The v1 syntax applies with three additions. A source whose first directive or instruction is `.version 2` assembles to a v2 image, and only such a source may use opcodes 18–3B. `.word VALUE` emits one data word, a number or a label. In a v2 source every operand except a context code may be a label, which stands for its byte address, so `LIT handler` yields a function pointer. Numeric branch targets are not checked. `RDCTX` and `WRCTX` take a code 0–7. The disassembler prints `.version 2` first for a v2 image and prints a word that is no valid instruction as `.word`, so its output reassembles to the same image.

`load_native` selects the microcode image by the header version ([ABI v6](../abi/c-odin-v6.md#capacities-and-images)), installs it, clears RAM, writes the image at zero and starts at NPC 0. ABI v7 extends the table with the v3 image ([ABI v7](../abi/c-odin-v7.md#native-images), [native ISA v3](native-v3.md)).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
