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
- The stack checks come before every other check: underflow (reason 1), then overflow of a push (reason 2), then the instruction's own trap.
- After a trap, NPC and the prefetch state are not specified beyond halting.

## Memory access

Byte accesses use the bus byte lanes: a `LOADB` reads the addressed byte of the aligned word and `STOREB` writes one lane. They apply to any mapped RAM, ROM or device address. A write to ROM, or any access to an unmapped address, faults `Memory_Error`.

Halfwords are little-endian: the byte at addr is bits 7:0. A halfword access requires an even address, which is always inside one aligned word. **A halfword access at an odd address faults `Memory_Error` and changes no memory.** The microcode implements this by issuing a word access to the unaligned address, which the bus answers with ERROR (see [bus memory v2](../bus/memory-v2.md)), so no new trap reason exists. `STOREH` is two byte stores. An even address cannot fail after the first byte succeeded, so no half-written halfword appears. Word `LOAD` and `STORE` keep their v1 alignment rules. A device register still requires an aligned full-word access, so byte and halfword access to a register returns ERROR.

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
- **LEAVE.** It requires FP < RS_BASE, otherwise traps with reason 3 and changes nothing. Then RSP ← FP, and FP ← the word popped from the return stack (RSP ← RSP + 4). Because the pop reads the slot at the old FP, a frame always unwinds to the state before its ENTER. A word-misaligned FP faults `Memory_Error`.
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
- **Transparency.** Between two native instructions no microcode scratch is live except A3, A7, A9, A12 and A13. An interrupted program resumes exactly where it was.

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
- Writing DSP or DS_BASE discards every on-chip data-stack entry without writing it back. After `WRCTX 3` DSP is also 4 more than before, because the operand was popped. A kernel executes `SPILL` before either write so the old stack's RAM image is valid.
- Values are not validated. A DSP, RSP or FP that is misaligned or outside its limits gives unspecified but contained faulting behavior: a reason 1–4 trap, `Memory_Error`, or wrong data. Only the kernel writes these.
- A task switch is: `SPILL`, `RDCTX` the old task's registers into its control block, `WRCTX` the new task's values in dependency order, `IRET`.

`SPILL` writes every on-chip data-stack entry to its home address and drops them from the chip. DSP and the logical stack are unchanged. On an empty stack it does nothing visible. The microcode uses a `LOAD` of the home address of TOS, which triggers the coherence write-back.

## Scratchpad conventions

The frame pointer and the handler address are microcode conventions, not CPU state. Reset clears scratchpads and the native microprogram's init then sets them:

| Word | Use |
| --- | --- |
| A3 | Pair heap cursor HP |
| A4 | The constant 4 |
| A7 | Pair heap start |
| A9 | Pair heap end, equal to DS_LIMIT |
| A12 | FP, initially RS_BASE |
| A13 | Interrupt handler address, initially 0 |

## Memory layout

The v1 layout is that of [native v1](native-v1.md#calling-convention). The v2 layout:

| Region | Inclusive byte addresses | Use |
| --- | --- | --- |
| Code, data, then heap | `00000000–00BFFFFF` | The image loads at zero. The heap starts at the image end and grows up. It is managed by the runtime and not by microcode |
| Pair heap | `00C00000–00DFFFFF` | Two-word cells, allocated upward. HP in A3 |
| Data stack | `00E00000–00EFFFFF` | Empty SP at `00F00000`, DS_LIMIT `00E00000`, DS_BASE `00F00000` |
| Return and frame stack | `00F00000–00FFFFFF` | Empty RP at `01000000`, RS_LIMIT `00F00000`, RS_BASE `01000000` |

At init, the v2 layout sets A3 = A7 = `00C00000` and A9 = `00E00000`. A CONS in the v2 layout traps with reason 5 when the pair heap is exhausted at `00DFFFFF`, as v1 does at its end. The v1 layout is unchanged.

## Native image

A C32N v2 image starts with `43 33 32 4e 02 00 00 00` and holds 1 to 3,145,728 words (12 MiB, the code region) loaded contiguously from zero. The rest of RAM is cleared. Version 1 images keep the v1 header, size limit of 262,144 words, validation and layout. A version 1 image may contain only opcodes 00–17, and the loader rejects higher opcodes as it rejected them before, so v1 programs and their snapshots behave as before.

A version 2 image holds code and data mixed, so the loader cannot tell instruction words from data. It checks only the header, a size that is a whole number of words, and the word limit. It checks no encodings or branch targets. A bad opcode, operand or target faults when executed. Source tools validate source instead.

`load_native` selects the microcode image by the header version ([ABI v6](../abi/c-odin-v6.md#capacities-and-images)), installs it, clears RAM, writes the image at zero and starts at NPC 0.
