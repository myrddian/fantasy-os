<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CADR and the CONS-32 design

MIT's 1977 progress report documents the early personal Lisp machine project, including systems programming in Lisp, a dedicated machine per user, tagged data, an editor and storage management. The CONS preceded CADR. MIT AI Memo 528 describes CADR as a revised processor intended to interpret the compiler's compact 16-bit Lisp order code. Its datapath and microinstruction classes are the precedent for CONS-32. [MIT AI Memo 444](https://hdl.handle.net/1721.1/5751) · [MIT AI Memo 528](https://hdl.handle.net/1721.1/5718)

## Datapath and sequencing

- CADR has two 32-bit source buses and a result bus. A reads from a 1,024-word A scratchpad. M reads from a 32-word mirror of the low A addresses or a functional source such as the Q register, memory data or a stack register. Some M destinations can concurrently perform a hardware function, such as triggering a memory operation.
- The memo describes 48-bit microinstructions and labels parity separately as IR48. Its 14-bit micro-PC can address up to 16K writable words. An internal 32-entry micro-return stack is distinct from the 1,024-word PDL buffer that caches the top of the guest operand stack.
- ALU handles arithmetic and bitwise work, with shifting and Q-assisted multiply and divide steps. BYTE rotates a source and supports extraction, deposit and masked substitution. Tag fields, pointer fields and instruction fields are examples of data that can travel through this machinery. Lisp instruction encoding remains a decision of the microcode and compiler.
- JUMP can test M-bus bits and internal conditions. DISPATCH selects up to seven bits from M and combines them with a base to address a 2K table. The table controls the target and transfer type. CADR branches and calls can execute or inhibit a delay instruction. The POPJ bit allows some instructions to return concurrently with other work. CADR can write its own control store and dispatch memory.
- Functional sources and destinations connect microcode to a two-level virtual map, which covers 24-bit virtual word addresses and forms 22-bit physical word addresses. CADR's timing and memory behavior include hardware-specific registers, variable microcycle lengths and external bus interactions.

[Memo 528 text, Overview, Data Paths, Flow of Control and Main Memory](https://www.unlambda.com/cadr/memo528.html) · [Contemporary schematic walkthrough](https://muir.metebalci.com/cadr/)

## Related machines and implementations

| Reference | Lesson for CONS-32 |
| --- | --- |
| Historical CADR microcode and Brad Parker's preserved tape release | The Lisp order code and the microcode executable are separate artifacts. Preserve that distinction so macroinstruction semantics can evolve without changing the hardware interface. [Tape release](https://unlambda.com/mit/index.html) |
| Brad Parker's FPGA ports | Parker describes cpus-cadr as a direct, problematic netlist port. His cpus-caddr rewrite uses synchronous RAM and revised clocking and is reported by its author to boot a Lisp load band. This supports making clock edges and memory latency visible early. [cpus-cadr](https://github.com/lisper/cpus-cadr) · [cpus-caddr](https://github.com/lisper/cpus-caddr) |
| usim | The emulator models the CADR and enough peripherals for a Lisp Machine environment. Use it for historical observations if a later investigation needs one. CONS-32 vectors must be derived from its own semantics. [usim](https://tumbleweed.nu/r/usim/doc/trunk/README.md) |
| Symbolics 3600 | The later design uses tagged data and hardware stack support. Tag checks can be useful throughout the instruction set, but the 3600's 36-bit representation would require a different memory and ABI. [3600 technical summary](https://www.bitsavers.org/pdf/symbolics/3600_series/3600_TechnicalSummary_Feb83.pdf) |
| Bowman's J1 Forth processor | Small stack processors benefit from explicit, bounded stack state. A future guest stack buffer and the micro-return stack have separate responsibilities. [EuroForth 2010](https://www.complang.tuwien.ac.at/anton/euroforth/ef10/proceedings.html) |
| TempleOS and HolyC | Immediate top-level execution, interactive native compilation and a single-address-space environment inform HolyC32 and the guest OS. [TempleOS archives](https://templeos.info/) · [TempleOS documentation](https://tinkeros.github.io/WbTempleOS/Doc/FAQ.html) |

The initial implementation decisions and their consequences are in the [architecture decision records](../adr/0001-0005.md). Source reuse decisions are in the [provenance report](../provenance/sources.md).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
