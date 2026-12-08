<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Packed native software contract

**Proposed by [ADR 0024](../../docs/adr/0024-packed-native-instructions.md).** This draft defines
the ABI and container changes for [native v6](../isa/native-v6.md).

## Host ABI and control images

ABI v14 required `cons32_cpu_abi_version() == 14` before CPU allocation. See [ABI v15](c-odin-v15.md)
for the batched machine interface. CPU storage remains
opaque. The 32 MiB FAT medium, RAM and device APIs from [ABI v13](c-odin-v13.md) carry forward.
CPU initialization, reset and `cons32_cpu_load_program()` select the sole v6 native decoder and
the existing v5.1 device response behavior. `cons32_cpu_load_program_profile()` and
`CONS32_BUS_PROFILE_V5_1` remain callable with selector 1. The former rejects every other CPU
selector without replacing the machine. The separate device APIs retain their independently
versioned profile arguments. `CONS32_BUS_PROFILE` always observes 1 on a v6 CPU.

Append four read-only signals after `CONS32_CLOCK_HIGH_LATCH`, in order
`CONS32_NATIVE_LENGTH`, `CONS32_NATIVE_OPERAND`, `CONS32_NATIVE_OPERAND_VALID` and
`CONS32_FAULT_PC`. Native length is zero before a first admission, then 2 or 6. The
operand value is zero while invalid. The existing dispatch counter and IR observations
work at both halves of the fetch word. `cons32_cpu_snoop_ram_write(state, address, length)`
is a no-edge notification after the host commits validated RAM bytes. Its nonempty byte range
must be entirely within guest RAM and may not wrap. A zero length has no effect. The CPU
checks overlap with its queued or outstanding word ranges. Monitor, desktop and MCP use it
through their shared machine write path. Snapshot restore replaces RAM and prefetch state
together, so it requires no such notification.

C32U v3 uses header bytes `43 33 32 55 03 00 00 00`. Its extent stays 34,824 bytes with
4,096 little-endian u64 control words then 1,024 little-endian u16 dispatch entries as in
[C32U v2](../microcode/format-v1.md#portable-program-image). The v6 native fetch spec defines the new
`NEXT_WORD` semantics and M source 31. The assembler and disassembler use the v3 control
word rules. Control image readers reject the v2 header, even for images that only execute
microwords. Native compiler and assembly output targets v6. C and HolyC32 expose
`__CONS32_ISA__ == 6` and `__CONS32_PROFILE__ == 1`. Test feature eligibility explicitly for
v6 when a path used to compare with the encoded v5.1 selector. Lisp, GFX, SND, block operations,
refusals and the clock builtins have the same availability on v6.

## Snapshot v12

The current loader also supports [snapshot v13](../snapshots/format-v13.md),
[snapshot v14](../snapshots/format-v14.md) and [snapshot v15](../snapshots/format-v15.md).

The header is `43 33 32 53 0C 00 00 00`. RAM, ROM, the device payload and all file extents
remain those of [snapshot v11](../snapshots/format-v11.md). The total remains
40,384,780 + RAM bytes. CPU block v5 keeps 5,552 little-endian u64 words and the order of
the v11 fields. CPU word 41 is always 1. The formerly reserved words are:

| Word | Value |
| --- | --- |
| 49 | Decoded native operand, zero if invalid |
| 50 | Operand-valid bit, 0 or 1 |
| 51 | Last admitted native length, 0, 2 or 6 |
| 52 | FAULT_PC |
| 53–63 | Reserved, zero |

Validate the v3 control words, v6 MIR, field widths and edge-consistent CPU state before
altering the destination. A valid operand requires a legal canonical operand opcode, nonzero
instruction length and an executing CPU or one waiting for its handler's bus transaction.
A nonzero length requires canonical IR and even IR_ADDRESS. A six-byte length requires an
operand opcode. A two-byte instruction may have any canonical opcode through `FD`, including
custom no-operand opcodes, regardless of later edits to the dispatch table. CPU states with
no completed dispatch may have length zero. The modulo
dispatch counter may also wrap to zero after completed dispatches. A poisoned queue entry
has a zero data word. Exactly as on execution, a pending prefetch address is the aligned
head address plus four times the queued count. An odd NPC has an empty queue and no
outstanding prefetch, but is representable before it is faulted. A reply that settled on
the saved edge is usable on the first edge after restore. No saved extra arrival flag is
necessary. Breakpoints, host profiling and desktop state do not enter the snapshot. Restore
rejects every earlier snapshot version and leaves the destination unchanged on rejection.

## ELF objects v2

ELF32 little-endian `ET_REL` keeps the nine sections and symbol roles of
[ELF v1](elf-v1.md). Every reader requires `e_flags == 0x00000006`, `e_machine == 0xC032`
and `e_version == 1`. Existing absolute devices, imports and symbol visibility work as in v1.
Version 1 uses flags zero and is rejected by the compiler linker, test linker, boot stage,
kernel loader and host kernel-object inspector.

- `.text` is a stock instruction stream with `sh_addralign = 2` and an even byte length. It is laid
  out in link order, with each input starting on a four-byte boundary. When the preceding
  input ends halfway through a word, the linker inserts a short NOP (bytes `43 00`) into
  the merged text. Sections and the
  section header table still begin on four-byte file offsets, and file padding outside the
  section length stays zero. `.data` and `.bss` keep four-byte internal alignment and lengths.
- With the loaded text base word-aligned, data starts at the next word boundary after text
  and BSS starts at the end of data. If text ends a halfword before data, the two load-image
  bytes in the gap contain `FF FF` and do not belong to either section. Placement, extent
  checks, allocators, symbol reporting and debugger section ranges use the same calculations
  without rounding up the actual text size. Fixed kernel and task slot layout carries forward.
- Each validator decodes text once from its first slot and uses indexed starts or an ordered
  pass for relocation and symbol checks. Text function symbols and executable entries resolve to actual instruction starts. Section symbols and existing end markers may
  name an allowed section boundary. A statically resolved branch or call to text must also
  resolve to an instruction start. Each symbolic reference outside its input section reserves
  a long field, and link and load preserve the instruction length. Word data with code
  pointers stays word-aligned and may point to either half of an instruction word. C compiler
  jump tables continue to go into ELF `.data`, even when the same intermediate list embeds
  them in flat code output.

| Relocation | Section and field | Calculation |
| --- | --- | --- |
| `R_CONS32_32 = 1` | `.rel.data` offset of aligned data word | `S + A` modulo 2³² |
| `R_CONS32_N32 = 2` | `.rel.text` offset `P + 2` of a long native operand | `S + A` modulo 2³² |

`S` is the resolved symbol address and `A` is the little-endian addend in place. `REL` entries
stay eight bytes. The type-2 field offset may have bit 1 set. Use explicit byte operations for
type 2 on host and guest. Verify the whole field lies in its section, that decoding reaches the
owning instruction at `P`, and that it is a legal prefixed operand. Relocation entries are
in strictly increasing byte-offset order within each section. Reject opcode offsets, repeated
fields, wrong relocation types or other alignments, overrun and section overlap.
No 8- or 16-bit relocation is emitted. A linked relocatable preserves the relocation type
and the byte location of its field when it rewrites the symbol and addend. Check malformed
objects before publishing executable code. Apply the same placement rules in the standalone
toolchain and in boot and live loaders.

## Assembly and debug tools

Flat native assembly may contain data and illegal slots. `.half` emits a raw little-endian
16-bit value and `.word` emits an aligned raw little-endian 32-bit value. Apply word alignment
before binding the label of embedded word data or a compiler jump table. A flat text-to-data
alignment gap uses a single `FF FF` slot. A flat BSS or ordinary data gap uses zero.
Executable symbols, relocation offsets and branch labels are measured in bytes. The compiler's
`-S` output and the native disassembler use the same spelling as the assembler. An operand
mnemonic may end in `.long` to force six bytes or `.short` to force two. A forced short form
requires a representable operand and a statically known target for a transfer. Disassembly
prints the explicit suffix for operand forms where the assembler can reproduce the bytes.
For invalid or truncated encodings, and for otherwise decodable instructions the assembler
would reject, emit every available slot of that encoding as `.half`. This includes
custom opcodes without stock names, odd absolute transfer targets, invalid context selectors
and short transfer targets that wrap the 32-bit address space. The whole raw long encoding is retained, including extension slots.

Choose a short immediate when its full 32-bit value round-trips under its short decoding rule.
Known same-section labels in branches and calls use byte difference from the prospective short instruction's
end, divided by two. Normal toolchain layouts do not wrap and the assembler rejects a forced
short operand outside its range or an odd static control target. Start automatic transfer
relaxation with all candidate transfers long. In each pass shorten an eligible transfer
using its prospective layout, with its own shortening applied to targets after it. Changing
an instruction by four bytes preserves later word data alignment. Shortening other instructions
cannot increase a forward span or the magnitude of a backwards span. Iterate in source order
until no change, then report any forced-short range error. Keep unresolved transfers, numeric absolute targets without a forced width, and
address-bearing operands long. Explicit full-width data and static-address expressions retain
their prior relocation meaning.

The monitor, desktop debug view and MCP use the same decoder and even byte addresses for
native stepping, breakpoints, code display and symbol/backtrace lookup. A breakpoint stops on
successful admission at the exact IR_ADDRESS, before the first handler microword. Separately
admitting bytes at an operand slot is observable only after control transfers to that slot.
Step-over uses the decoded `CALL` length, 2 for `CALLI`, and the exact next byte address.
The profiler still counts each NATIVE_COUNT increment as one dispatch and assigns its clock
interval to canonical IR. Two admissions in one fetch word produce two dispatches. Rejected
headers, failed extensions and vector entry produce none. Host RAM read and write widths
retain their existing validation.

## Kernel shims and audited leaves

The null page stays filled with ones. Kernel symbol entry `i` still points to `0x2000 + 8*i`.
Each eight-byte shim has NOP at offset 0, a long JMP header at +2, and the aligned 32-bit
destination at +4. Its header word is `0x0EFE0043`. Initialize a new shim completely before
making the symbol visible. A live rebind or withdrawal changes the target with one aligned
volatile store at +4, keeping the two header slots fixed. Snoop invalidation and atomic native
admission make a caller see either complete destination. A target admitted before a rebind
may still be taken after the rebind. The calling convention and shim address and stride carry
forward without any thunk data stack effects. Interrupt and debugger tools can observe the
JMP at +2 independently of the shim's entry NOP.

Kernel strict-refusal guards check the exact same owner text and enabled operation using
packed bytes and safe extent checks. A certified leaf is a long `LIT` of the exact device
address, immediately followed by canonical `LOAD` or `STORE` at the guarded PC, then canonical
`RET` or `LEAVE; RET`. Establish the leaf start, the guarded operation and the recovery
entry as instruction boundaries within current owner text, by decoding the owner's text stream
or starting from a known certified leaf boundary. Check the complete sequence at
registration and at delivery to handle edits. Decode the guarded opcode and compare it with
the direction of the reported strict refusal. A native admission failure has cause zero and
cannot match that guard. Do not infer an executing fault PC by subtracting the previous
native instruction's length from NPC.

The Lisp audited divide leaf must be regenerated and verified with packed instruction boundaries.
Verify the entire bounded sequence from the leaf's known entry, including operand handling and
return, before arming its reason-9 guard at the decoded DIV PC. The exact sequence is a fixture
shared by the C emitter and the Lisp guard, or an explicitly fixed packed assembly leaf with
the same calling convention. A failed audit does not arm recovery. Validate word-aligned
frame buffers and stack homes as before. Frame pointer fields retain their word alignment.

The stable packed Timer 1 routine accepts the far period store 20 edges after the
`RDCTX 15` sample from an even-slot entry (address bit 1 clear) and 21 from an
odd-slot entry. With `--frames` the intervals are 21 from the even slot and 20 from the odd
slot. The routine selects the correction before the sample and subtracts 19 or 20 from the delay
because the accepting edge also decrements the timer. The near branch gives period
one and accepts the store after 22 edges from either slot. These counts were
remeasured when the routine's locals moved onto the data stack
([ADR 0034](../../docs/adr/0034-stack-resident-locals.md)). They were 33 for the far
store and 29 for the near branch from either slot, and before the peephole bundle
35 and 37, and 31 and 33, by slot. The locked high/low deadline recheck and
minimum period carry forward, including across a low-word wrap. Remeasure both
entry alignments if instruction selection or the shared bus timing changes.

## Lisp modules and disk

A v2 Lisp band `C32L` requires native ISA 6. Its portable roots, object records, CRC, slot
selection and save protocol are unchanged from [band v1](../lisp/band-v1.md). The band reader
rejects older versions before constructing or publishing the world. Valid v2 bands store only
v2 `C32M` modules. A source manifest, runtime source and serialized executable band have distinct
roles during boot. Recompile native modules from source using the v6 toolchain.

A v2 `C32M` module keeps the eight-u32 header. It sets word 1 to 2, word 2 to 6, and word 3
to the even code byte count. Packed code begins directly after the header. Zero padding to the
next four-byte boundary lies outside that native byte count. Entry offsets remain u32 byte
offsets from the code start and must identify decoded instruction starts. The entry table and
following records are word-aligned. A relocation's first word is now a byte offset to the
full 32-bit operand in a long encoding and the zero operand placeholder is checked at that
offset. The remaining two words keep v1 kinds and targets. An internal code target must be
a decoded instruction start. Literal and bridge relocations use the same tagging and ordinal
ABI. Before making code callable, check the full record bounds, strict relocation order and
unique fields, and validate each long operand and destination. Patch the operand using
byte operations while the module is privately owned. Existing code page allocation,
ownership, publishing and portable world graph checks carry forward. Module code is fully
decoded and contains no interleaved data.

Update the Lisp native emitter, fixup arithmetic, bridge integration, host seeder, cache
reader and band writer together. A present incompatible `/LISP/COMP.B2` or library `.C32M`
cache is diagnosed and cannot execute. Source boot treats an incompatible cache as missing
and regenerates it only with the v6 bootstrap and complete source manifest. A build missing
the compatible compiler/bootstrap or required sources fails explicitly. Invalid saved
bands use the normal valid-slot or source fallback. Rebuild boot stages, kernel, libc, tools,
shell, utilities, media applications, Lisp compiler, seed modules and Lisp bands into a fresh
system disk. The FAT format stays unchanged. Never expect copying a v6 boot stage onto an
old executable disk or resuming an old machine snapshot to migrate the installation.

## Software fixtures

- Assemble short boundaries, explicit long operands at both half offsets, invalid raw slots
  and branch ranges through a word-aligned flat jump table. Require byte-exact reassembly.
  Include `0E FE` at address zero (wrapping short jump), `FE 0E 01 00 00 00` (odd long target)
  and `39 13` (invalid RDCTX code), each emitted back as raw slots.
- Compare flat and ELF executed results for a switch at odd halfword text length. Test type 2
  at offsets congruent to 0 and 2 modulo 4, present as zero-based addends before link and
  resolved after load. Reject old markers, misplaced, overlapping and truncated relocations.
- Rebind a shim between two admitted calls and during a queued long JMP. Check the aligned
  target store, an already admitted unchanged target and the updated target on later admission.
- Recheck strict refusal, Lisp divide recovery, v5.1 media and block restart under a live
  kernel. Reject v1 modules, bands and prior machine snapshots. Restore a v2 band from a
  fresh v6 disk and verify code pointers, module byte relocations and compiler rebuild identity.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
