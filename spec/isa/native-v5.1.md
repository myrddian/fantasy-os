# CONS-32 native ISA v5.1 block operations

The v5.1 image profile extends the v5 stack machine and keeps its RAM-dependent layout.
A C32N v5.1 header is `43 33 32 4E 05 01 00 00`. The assembler directive is
`.version 5.1`. The compiler option `--isa=5.1` keeps `__CONS32_ISA__` at 5 and
sets `__CONS32_PROFILE__` to 1. Earlier targets define the profile as 0. Earlier headers
select their original microprograms. [Native ISA v5](native-v5.md) ·
[ADR 0021](../../docs/adr/0021-microcoded-block-operations.md)

| Word | Name | Stack effect | Transfer |
| --- | --- | --- | --- |
| 3E | MOVEW | dst src n → remaining | 32-bit words |
| 3F | MOVEB | dst src n → remaining | Bytes |
| 40 | FILLW | dst value n → remaining | 32-bit words |
| 41 | FILLB | dst value n → remaining | Low byte of value |
| 42 | OUTW | port src n → remaining | Words from RAM to a fixed device address |

Addresses are byte addresses. Operands and the result are raw words. A successful block
replaces three operands with zero. A byte move takes the same aligned full-word read path
as LOADB, then selects and stores the byte lane. OUTW requires an aligned port in
`F0000000–F005FFFF` or `F0100000–F02FFFFF`. Device decoding and effects remain those of the
bus. [Bus layout](../bus/memory-v5.md) · [Device responses](../bus/memory-v6.md)

The stack must have three readable operands. A nonnegative zero count skips address checks and
transfers. Otherwise the length in units comes from bits 30:0. A MOVE with bit 31 set
explicitly requests backwards transfer and requires a nonzero count and dst greater than src.
Other instructions require bit 31 clear. Ordinary MOVE uses backwards transfer when dst is
inside the source range and above src. The direction remains backwards across resumed chunks,
even once their residual regions are disjoint.

Every nonempty word transfer checks alignment before any data transfer. A misaligned
operand produces a bus error at that address. Address calculations must fit in 32 bits.
Trap 15 rejects wrapped ranges, an invalid reverse request, an OUTW source outside RAM,
an OUTW port outside the device windows, a bad operand stack home, any transfer range
intersecting the current data-stack homes and a destination covering the current opcode word.
The failure preserves the operands. Initial depth below three is trap 1.

## Chunks and progress

At most 32 units retire in a native dispatch. A completed store commits one unit. Before
issuing the next access, record the reduced count and pointers on the data stack. Forward
transfers advance the addresses that vary per unit. Fills retain the literal and OUTW
retains the port. Backwards transfers retain both bases and set bit 31 in a residual count.
The pending word address can then be computed from the bases and remaining count.

If units remain after the chunk, assign NPC to the block opcode's address and dispatch again.
Interrupts, breakpoints and native single-stepping see another ordinary dispatch at that
address. On preemption, the three operands are the only block state that must survive.
Snapshots taken within a chunk preserve the in-flight operation and replay its edges.

A conventional bus error delivers reason 12 when vectored. A strict device refusal delivers
reason 14 and records the exact bus address and kind of the failing access. In either case
the failing unit is uncommitted, earlier stores stand and the data stack identifies the first
unit without a successful store. A flagged device refusal consumes the three operands and
returns the positive number of units outstanding. A refused source read makes no destination
write. A refused store stops the block before its next unit. For a backwards move the result
is the length of the uncommitted prefix. For OUTW it is the number of source words still to
write to the port. The sticky first refusal is a diagnostic. Across interruptible chunks,
another transaction may replace the latest reply, so the remaining count is the guaranteed
result.

## Device refusal context

`RDCTX 11–14` reads the sticky count, first address, first kind and strict control. These
selectors are writable with `WRCTX 11–14`. Writing zero to count clears all three sticky
fields. Other writes to count, address and kind set the individual field. Strict control
uses bit 0. `RDCTX 18` reads the latest explicit transaction's refusal kind. Success
returns zero. Kind is the refusal code with bit 8 set for a write. Reset clears the
latches and sets strict. Read context selectors 0–10 and write selectors 0–7 retain
their earlier meanings.
[CPU response and halfword handling](../bus/memory-v6.md)

## Trap delivery

The [v3 trap frame](native-v3.md#trap-frame) keeps offsets 0–72 and reserves one additional
word at offset 76, for a total of 80 bytes. On reason 14 the delivery microcode copies the
latched exact refusal kind to that word after checking the handler and STATUS and before
transferring to the handler. The fault address at offset 48 identifies the same transaction.
The tail is meaningful only for a delivered reason 14. A caller with no handler, or a busy
frame, takes the existing halt path without writing the tail. Other reasons leave it alone.
A fault while writing the extended frame follows the existing delivery failure rules.
The earlier native profiles retain their 76-byte frame.

## Clock context

| Selector | Register | Meaning |
| --- | --- | --- |
| 15 | CLOCK_LO | Read the low 32 bits of the clock and capture its high word |
| 16 | CLOCK_HI | Read the captured high word |
| 17 | Saved high-word latch | Read or restore the captured high word for context transfer |

`RDCTX 15` samples the 64-bit CPU edge count since reset at the start of the
indexed microword's retiring edge. It pushes the low word and commits the high
word from that same sample. A stalled or suppressed microword leaves the latch
unchanged. `RDCTX 16` and `RDCTX 17` return the captured word without changing
it. `WRCTX 17` consumes one stack word and replaces the entire captured word.
Selectors 15 and 16 are read-only. Reset clears the latch. Kernel contexts can
save and restore the latch around a context switch or a kernel clock sample.
[Indexed microwords](../microcode/format-v1.md#indexed-context-extension-native-v51-abi-v12)

## Edges

Count edges from dispatch of the block to the next native dispatch. The fixtures use three
LITs followed by the block and HALT, with operands outside the live data-stack homes.
Explicit backward cases set bit 31 and have dst above src. The table includes validation,
stack writes, bus waits and boundary prefetch in that state. The transaction component is
six edges per copied RAM word or byte, three per filled RAM word or byte, and five per
accepted OUTW word to the sound SRAM port (three for RAM and two for the port). The
remaining edges retire microinstructions or wait for stack operands and prefetch.
Continuation adds a fetch after NPC is reset to the block address. The tests measure both
the first chunk and redispatch. Starting cache residency and prefetch can change the
prerequisite waits.

| Operation | 1 unit | 2 units | 32 units | 33 units by chunk |
| --- | ---: | ---: | ---: | --- |
| MOVEW forward | 118 | 144 | 924 | 937 + 118 |
| MOVEW explicit backwards | 124 | 147 | 837 | 847 + 124 |
| MOVEB forward | 106 | 132 | 912 | 925 + 106 |
| MOVEB explicit backwards | 112 | 135 | 825 | 835 + 112 |
| FILLW | 90 | 111 | 741 | 754 + 90 |
| FILLB | 81 | 102 | 732 | 745 + 81 |
| OUTW to sound SRAM | 121 | 146 | 896 | 909 + 121 |
