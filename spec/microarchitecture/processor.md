<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

> Superseded by [processor v1](processor-v1.md).

# CONS-32 prototype datapath

| Mechanism | Original CADR | CONS-32 v0 |
| --- | --- | --- |
| Datapath | 32-bit, A and M sources, result bus | 32-bit, same source/result arrangement, one explicit destination |
| Scratchpad | 1,024-word A bank with low 32 mirrored into M | Independent 16-word A and M banks, 32 bits each |
| Microstore | Up to 16K writable 48-bit words, 14-bit micro-PC | 256 writable 48-bit words, 8-bit address |
| Sequencing | Conditional JUMP, calls/returns, optional delay, DISPATCH | Conditional JUMP, CALL, RET and HALT with no delay slot. DISPATCH uses a 256-entry target table |
| Stacks | 32-entry micro-return stack and separate 1K-word PDL buffer | Eight-entry micro-return stack. Guest operand-stack design follows later |
| Guest memory | Two-level virtual map, Xbus and Unibus hardware | Flat, byte-addressed 32-bit synchronous bus with RAM and ROM |
| Tags | Lisp representation manipulated by microcode and supported by hardware assists | BYTE operations can manipulate tags. The guest tag encoding is open |
| Boot and recovery | Boot PROM and writable control memory | The host loads a validated image. Odin holds a known-good boot program for recovery |

A source comes from the A bank. M source comes from the M bank or a constant. Latched sources feed the ALU or bit-field logic. The result mux feeds the A/M bank write port and condition flags. A branch reads the previously committed flags. The control store has one port. Cold initialization fills the control store with HALT and marks every dispatch entry unset.

| Edge | Transition |
| --- | --- |
| Fetch | Latch one control word at the current micro-PC. |
| Read | Validate the word. Sample A and M for ALU or BYTE and M only for DISPATCH. JUMP leaves both operand latches untouched. |
| Lookup | DISPATCH only. Extract the unsigned M field and add the table base. Fault with `Dispatch_Overflow` before table access if the index exceeds 255. Otherwise latch the index, read its entry and fault with `Dispatch_Missing` if it is unset. A valid entry is latched for Execute. |
| Execute | For LOAD or STORE, check the fall-through address and start a bus request. Otherwise retire the instruction and choose the next micro-PC. For ALU and BYTE, commit flags and the destination with the micro-PC. For DISPATCH, commit the latched target. A taken branch commits its target on this edge. |

ALU, BYTE, JUMP, CALL, RET and HALT take three clocks from Fetch. DISPATCH takes four on success. HALT retires with the micro-PC on its own address. TRAP faults on its third edge, preserving the micro-PC, with a reason byte in the latched instruction. Invalid encodings fault on Read. A fall-through past address 255 faults on Execute before writeback.

CALL saves the following microaddress and transfers to its target on Execute. A call at address 255 faults with `PC_Overflow` before checking stack capacity. A full stack faults with `Return_Overflow`, and a return from an empty stack faults with `Return_Underflow`. These faults leave stack depth and the micro-PC unchanged. CALL, RET and DISPATCH preserve flags and scratchpads.

A halted or faulted tick is idle. Every running edge advances the 64-bit clock counter modulo 2^64. The micro-PC remains on a faulting instruction. Warm reset clears scratchpads, stack, latches, flags, counters and sequencing state and retains both stores. Odin's reset restores the known-good image and resets execution. The observed dispatch index holds the most recent in-range lookup index, including a lookup of an unset entry, and resets to zero.

Control and dispatch entry writes take place between edges in Fetch, Halted or Faulted. The C API validates address and value before mutation. Full image load validates both input arrays before replacing both stores and resetting execution. A physical loader should hold the CPU stopped and take exclusive ownership of the stores on maintenance clocks.

## Guest memory

The [Phase 2 memory map and bus contract](../bus/memory-v1.md) defines the Bus Wait phase, acknowledgement, faults and reset behavior. The nominal 16 MHz target is separate from host wall time.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
