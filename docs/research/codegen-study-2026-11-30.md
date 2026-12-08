<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Code quality of the CONS-32 C compiler, 2026-11-30

This is a measurement study of what `cons32cc` emits for the hot loops of the kernel, LIBGFX and
the Lisp runtime. It asks how far each loop is from a careful translation for the same ISA, why,
and which compiler fixes would close the gap. Nothing in the compiler, the ISA or the microcode was
changed. Branch `codegen-study` from main 473148d, native ISA v6
([native-v6](../../spec/isa/native-v6.md)), stock microcode, M1 Max host.

## Summary

The compiler is a one-pass tree walker over a stack machine. Every local lives in the frame, so
locals cost an `LDL` of 4 clocks or an `STL` of 5. Every call pays `CALL`, `ENTER`, `LEAVE` and
`RET`, about 37 clocks before the body runs, and the prologue spills each argument with an `STL`.
Its peephole pass has five rules. In every workload measured, frame traffic and call overhead
take most of the clocks:

| Workload | Clocks measured | LDL + STL | CALL + ENTER + LEAVE + RET | Prologue STL of arguments |
| --- | ---: | ---: | ---: | ---: |
| Loader: DUEL `elf_parse` (`make bench-loader`) | 8,695,226 | 35.6 % | 6.6 % | 1.7 % |
| Boot: `kernel.c32n` on `system.img`, first 30 M edges, busy part | 22,865,152 | 39.4 % | 6.8 % | 1.5 % |
| DUEL frame: `bench-soccer.img`, frames 361–390 | 7,999,980 | 20.9 % | 29.5 % | 1.6 % |
| Lisp REPL bench form, Return to `300` | 56,099,999 | 33.6 % | 27.2 % | 8.4 % |
| Console: `cons32_putc`, 2,000 characters (`make bench-console`) | 1,443,699 | 18.7 % | 15.1 % | 0.8 % |

Boot's busy part leaves out 7.1 M clocks parked in `WAITIRQ`. About two thirds of the DUEL frame is
the scene-wait poll loop (`gfx_scene_wait`, `gfx_scene_poll`, `gfx_idle`, `TaskYield`, `Schedule`
and the queue and lock helpers). Gains there buy headroom, not frame rate.

Ranked recommendations. Gains are estimated from the measured counts and the per-instruction
costs below, not measured with a changed compiler. They overlap and do not simply add.

| Rank | Fix | Kind and size | Needs ISA? | Loader | Boot | DUEL frame | Lisp REPL | Risk |
| ---: | --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| 1 | Inline small functions (up to about 30 instructions) and build the kernel and LIBGFX as one `--compile-all -c` unit each, as LISP is | Inliner, medium to large (AST level, about 500 lines), plus a Makefile change | No | −4.6 % | −2.8 % | −18 % | −15 % | Medium |
| 2 | Keep hot locals on the data stack: `--cache-loop-locals` for ELF objects, pointers and two locals, plus forwarding a value within a block with `DUP` or `OVER` instead of `STL`/`LDL` | Stack allocator, large; the loop part, medium | No | −10 % | −3 % | −3 % | −5 to −8 % | Medium to high |
| 3 | Peephole and condition-code bundle: `&&`, `\|\|` and `!` as jumps; `EQ; LIT 0; EQ; JZ` to `SUB; JZ`; `LIT 0; JZ` to `JMP`; folding constants and narrowing casts; no mask before `STOREB`; the stored value before the address; no `SWAP` before a compare of pure operands; `LIT.long sym` plus an offset as one addend; `LOADBS; JZ` to `LOADB; JZ`; no second 0/1 normalisation of a bool | Peepholes plus condition codegen, small (about 250 lines) | No | −3.6 % | −2 % | −4.1 % | −3 % | Low |
| 4 | Cheaper frames: `ENTER` and `LEAVE` in fewer microwords, about 13 + 9 clocks to 6 + 5, and `STL` in 2 microwords | Microcode | Yes: flag to the ISA owner | −3.6 % | −4.7 % | −10 % | −11 % | ISA owner's call |
| 5 | Branches: `JNZ`, then a fused compare and branch | New opcodes, compiler support small | Yes: flag | −2.9 %, then −3.8 % | −1.7 %, then −1.9 % | −2.8 %, then −2.2 % | −1.9 %, then −1.4 % | ISA owner's call |
| 6 | Load and store with a displacement, `LOAD n` meaning `[TOS + n]` | New opcodes | Yes: flag | −2.4 % | −1.1 % | −2.4 % | −2.4 % (console −4.5 %) | ISA owner's call |
| 7 | Stack-exchange access: `XCH n`, `PUT n` and a buffer-read `PICK n`, so a one-pass compiler keeps a function's locals in the top 4–12 entries ([below](#stack-exchange-instructions)) | New opcodes, plus a medium compiler change: static depth tracking per function | Yes: flag | −18 to −26 % | −19 to −28 % | −18 to −28 % | −20 to −32 % | ISA owner's call; compiler medium |

Fix 7 overlaps fixes 1, 2 and 4: it takes the same frame and call clocks by another route, so
its figures do not add to theirs. Fixes 1 to 3 need no ISA change. Together they would take the loader's walk from 66 to about 48
clocks an instruction, the Lisp write barrier from about 370 to about 190 clocks a store, and the
REPL bench form by roughly a fifth. Of the existing opt-in modes, `--frameless-leaves`,
`--inline-static-leaves` and `--cache-loop-locals` work only for `--compile-all` native images
(not the ELF objects the kernel, LIBGFX and programs are made of) and are very narrow:
`--cache-loop-locals` did not change one clock of the walk below, measured in a native image.

## Method

- **Listings.** `cons32cc -S` for a self-contained file (here `compiler/elf_text.c`), and for
  objects a throwaway disassembler of the packed `.text`, both in the scratchpad. `-S` is not
  accepted with `-c` or for an object with undefined references.
- **Exact clocks per instruction.** A throwaway Odin tool on `simulator/machine` steps the machine
  one edge at a time and charges the clocks from one native dispatch to the next to the first
  one's address (`IR_ADDRESS`, `NATIVE_COUNT`), so fetch stalls and bus waits are included. It
  writes per-address counts and clocks, an opcode table and dynamic counts of instruction patterns.
  It gates on the bench phase word for the loader and console benches, profiles a window of edges
  for boot and DUEL, and for the REPL types the bench form of `tools/blockbench/idle.odin` and
  stops at the `300` line. Addresses were resolved against the objects' symbols at their load
  bases (kernel 0xCA8000, DUEL 0x42000, LISP 0x72000).
- **Hand versions** use the same ISA, frame layout and calling convention, with no change to the
  algorithm or to aliasing, and only what a compiler could derive. Their clocks come from the
  measured costs below. Pattern savings are counted at each pattern's measured costs.

Measured average clocks per instruction, which the hand counts use:

| Instruction | Clocks | Instruction | Clocks |
| --- | ---: | --- | ---: |
| `LIT` short, `ADD`, `SUB`, `AND`, `OR`, `XOR`, `SHL`, `SHR`, `MUL`, `NOT`, `DUP`, `OVER`, `DROP` | 1 | `LDL` | 4.1 |
| `LIT.long` | 3 | `STL` | 5 |
| `LEAL` | 2 | `LOAD`, `STORE`, `LOADB`, `STOREB` | 3.3–3.6 |
| `EQ`, `ULT` | 2.4–2.8 | `LOADBS` | 5.5 |
| `LT`, `GT`, `LE` (signed) | 4.7 | `LOADHS` | 7.5 |
| `SWAP` | 3 | `PICK` | 10.9 |
| `JZ` not taken / taken | 2 / 6 | `JMP` | 4 |
| `CALL` | 8 | `RET` | 6.5 |
| `ENTER` | 13 | `LEAVE` | 9 |
| `DIV`, `DIVU` | 270–290 | | |

## Causes, counted

Dynamic counts and the clocks each cause costs, as a share of the workload. "Saved" is what the
fix would remove at the measured costs, so it is the size of the cause.

| Cause | Loader | Boot (busy) | DUEL | REPL | Fix |
| --- | ---: | ---: | ---: | ---: | --- |
| Call overhead, `CALL`+`ENTER`+`LEAVE`+`RET` | 6.6 % | 6.8 % | 29.5 % | 27.2 % | 1, 4 |
| Calls to callees of up to 32 instructions, all clocks | 9.0 % | 7.5 % | 36 % | 34 % | 1 |
| Prologue `STL` of each argument | 1.7 % | 1.5 % | 1.6 % | 8.4 % | 1, 2 |
| `LDL` reloading a slot already used in the same block (saving 3 each) | 4.3 % | 2.0 % | 2.0 % | 3.9 % | 2 |
| All `LDL` and `STL` (ceiling for any allocator) | 35.6 % | 39.4 % | 20.9 % | 33.6 % | 2 |
| `EQ; LIT 0; EQ; JZ` (branch on `a != b` built as a value) | 1.0 % | 0.4 % | 0.9 % | 1.4 % | 3 |
| `LIT 0; JZ` and `LIT 1; JMP` to a `JZ` (`&&`/`\|\|` built as 0/1 then tested) | 1.0 % | 0.3 % | 0.8 % | 0.8 % | 3 |
| Constants not folded (`LIT 1; LIT 2; SHL`, `LIT 5; LIT.long ff; AND`) | 0.5 % | 0.6 % | 1.2 % | 0.4 % | 3 |
| Mask `LIT.long ff; AND` before `STOREB` | 0.5 % | 0.2 % | — | — | 3 |
| `SWAP` before `STORE`/`STOREB` (address evaluated first) | 0.4 % | 0.5 % | 0.3 % | 0.2 % | 3 (console 2.1 %) |
| `SWAP` before a compare of two pure loads | 0.2 % | — | — | 0.1 % | 3 |
| `LIT.long sym; LIT k; ADD` for a global's field | — | — | 0.9 % | — | 3 |
| Taken `JZ` over a `JMP` (an `\|\|` chain of rare exits) | 1.9 % | 0.5 % | 1.1 % | 0.8 % | 5 (`JNZ`) |
| Branch on nonzero built as `LIT 0; EQ; JZ` | 0.6 % | 0.8 % | 1.7 % | 1.0 % | 5 (`JNZ`) |
| Compare followed by `JZ` (fusable) | 3.8 % | 1.9 % | 2.2 % | 1.4 % | 5 |
| `LIT k; ADD` before a load or store (field or element offset) | 2.4 % | 1.1 % | 2.4 % | 2.4 % | 6 |
| `LIT.long` of a value below 65,536 | 0.6 % | 0.4 % | 0.1 % | 0.3 % | wider short `LIT`, ISA |

Not found to matter: sign or zero extension other than the byte masks above, and bounds checks.
The compiler emits none of its own. Division is costly (`DIV` 280 clocks, 2 % of the DUEL frame
from `scale` in `examples/lisp/robo-soccer/physics.c`), but it divides by variables, so it would
need a multiply-high opcode, not a compiler change. Signed compares cost 4.7 clocks against 2.7
for `ULT`. In the walk the sign is needed. For `ch < ' '` on a `uint8_t` it is not, and a compiler
that knew the operand range could use `ULT`.

## Loop 1: the loader's walk (`walk` in `compiler/elf_text.c`)

The inner `while` runs once per ordinary short instruction, 36,967 times for DUEL. Measured, per
iteration, with the clocks of each instruction:

```
__L204: LDL p 4      LDL end 4    ULT 3        JZ exit 2               p < end
        LDL p 4      LIT 1 1      ADD 1        LOADB 3                 p[1]
        LIT.long forms 3          LDL p 4      LOADB 4                 p[0]
        LIT 1 1      SHL 1        ADD 1        LOADHS 7.5              forms[p[0]]
        LT 4.8       JZ exit 2.7
        LDL p 4      LIT 2 1      ADD 1        STL p 5                 p += 2
        JMP __L204 4
```

22 instructions and 66 clocks. Of these, `p` costs three `LDL`s and an `STL`, 17 clocks. A hand
version that keeps `p` on the data stack for the loop, as `--cache-loop-locals` is meant to:

```
L: DUP 1  LDL end 4  ULT 3  JZ exit 2
   DUP 1  LIT 1 1  ADD 1  LOADB 3
   LIT.long forms 3  OVER 1  LOADB 4  LIT 1 1  SHL 1  ADD 1  LOADHS 7.5
   LT 4.8  JZ exit 2.7
   LIT 2 1  ADD 1
   JMP L 4
```

20 instructions and 48 clocks, 27 % fewer. With a `JNZ` the loop could be rotated to test at the
bottom and drop the `JMP`, for about 44. The rest is the ISA: `LOADHS` (the `int16_t` table) and
the signed `LT` are 12 of the 48 clocks. In a native image built with `--cache-loop-locals` the
walk ran in exactly the same clocks as without it, so the existing mode does not take this loop.
The inner loop is 2.88 M of the loader's 8.70 M clocks, so this alone is about −9 % of
`elf_parse`.

`signed_byte` is a static helper called for each short transfer: 3,746 calls at 56 clocks in the
callee plus the call, for a body that is a compare and a select. An inliner removes it.

## Loop 2: a relocation check (`check_relocations` in `kernel/elf.c`)

DUEL has 2,584 `.rel.text` entries. Measured per entry, with every instruction counted: the loop
body 321 clocks, and the calls it makes, `text_relocation` about 110, `elf_text_long` 363,
`elf_text_transfer` 68 and `elf_text_start` 112 (for 2,073 of them), so about 920 clocks. `LDL`
is 229 of them, `JZ` 153 and `STL` 94. About 190 are call overhead alone: four calls at about 37,
and nine argument `STL`s. The body's condition is one `||` chain of eleven terms:

```
LDL 12   LIT.long ff  AND   LDL 9   EQ   LIT 0   EQ   JZ +1   JMP fail     (info & 0xff) != type
LDL 13   LIT 0  EQ  JZ +1  JMP fail                                       index == 0
LDL 11   LDL 10  SWAP  ULT  JZ +1  JMP fail                               offset > length
...
LIT 0    JZ +2                                                            from the && in in_text ? :
LDL 4  LDL 13  LIT 2  SHL  LIT 2  SHL  ADD                                symbols + index * 4 words
LIT 3  LIT 2  SHL  ADD  LOAD                                              symbol[3]
```

Each term that is false, the common case, takes its `JZ` over a `JMP` at 6 clocks. Constants are
not folded (`index * 4 * 4`, `3 << 2`). `a != b` is built as `EQ; LIT 0; EQ`. `x == 0` goes through
`LIT 0; EQ` before a `JZ` that could test `x` itself. `offset > length` swaps its operands.

Hand version, same ISA. Fold the constants (5 places, 10 clocks). Test `index == 0` with
`LDL index; JZ fail` and `a != b` with `SUB; JZ`, about 15. Load `length` before `offset` instead of
the `SWAP`, 3. Inline the four small calls, about 190. That gives roughly 920 to about 700 clocks
an entry, and the 2,584 entries take about 0.56 M clocks off `elf_parse`. `elf_text_long` and
`elf_text_start` are in `compiler/elf_text.c`, a different object from `kernel/elf.c`, so the
inliner only reaches them if the kernel is compiled as one unit or the helpers move to a header.
Inside `elf_text_start` the map bit `(uint8_t)(1u << ((offset >> 1) & 7u))` is masked with
`LIT.long ff; AND` before an `AND` with a byte, where the mask can go. Its result is normalised
twice.

## Loop 3: libc `memcpy` and `strlen` (scalar path, `compiler/runtime/string.c`)

The word loop of `memcpy` copies four bytes in 27 instructions and about 62 clocks:

```
__L79: LDL n  LIT 4  ULT  LIT 1  XOR  JZ __L81                 n >= 4, built as !(n < 4)
       LDL sw  DUP  LIT 1  LIT 2  SHL  ADD  STL sw  LOAD        *sw++, 1 << 2 not folded
       LDL dw  DUP  LIT 1  LIT 2  SHL  ADD  STL dw  STORE       *dw++
       LDL n  LIT 4  SUB  STL n  JMP __L79
```

Peepholes alone (fold `LIT 1; LIT 2; SHL` to `LIT 4` twice; test `n >= 4` as `LIT 3; LDL n; ULT`)
give 23 instructions and about 56 clocks. A compiler that turned the three induction variables
into one pointer and a constant distance, kept on the stack, would need about 12 instructions and
30 clocks a word:

```
L: DUP LOAD  OVER LDL delta ADD STORE  LIT 4 ADD  DUP LDL end ULT JZ exit  JMP L
```

`strlen` takes 8 instructions and 26.5 clocks a byte: `LDL s; LOADBS; JZ; LDL s; LIT 1; ADD;
STL s; JMP`. The signed `LOADBS` only feeds a zero test, so `LOADB` serves, 2.5 clocks less. With
`s` on the stack (`DUP LOADB JZ; LIT 1 ADD; JMP`) it is 6 instructions and about 12.5 clocks, half.
For lengths above a few words the block operations of ADR 0029 (`MOVEW`, about one or two clocks
a word) remain the right path. These loops matter only for the short copies.

## Loop 4: the console's put-character path (`cons32_putc` in `kernel/vcon_grid.c`)

`make bench-console` gives 721 clocks a character without scrolling. `cons32_putc` itself is 435,
`kernel_lock` 45 and `kernel_unlock` 74, plus their two calls and the bench's wrapper. The fast
path's cell store:

```
LEAL ch  LOADB  LDL con  LIT 24  ADD  LOAD  STOREB                    con->at[0] = ch        18
LDL con  LIT 36  ADD  LOADB  LDL con  LIT 24  ADD  LOAD  LIT 1  ADD  STOREB   at[1] = attr  25
LDL con  LIT 24  ADD  DUP  LOAD  LIT 2  ADD  SWAP  STORE              con->at += 2           20
```

The repeated `con->at` loads are required: a byte store may alias `con->at`, so no compiler may
keep it. What a compiler can remove: the `SWAP` of each `+=` on a field (three of them, 9 clocks),
the signed `LT` for `ch < ' '` on a `uint8_t` (2), the `LIT 0; JZ` of the `||` (3), the
`LIT.long ff; AND` of `(uint8_t)c` that only feeds a `STOREB` (4), and the two lock calls if
inlined (about 75). That is about 90 clocks, 13 % of a character, mostly from inlining
`kernel_lock` and `kernel_unlock`, which live in another kernel object. A displacement load or
store would save about 2 clocks on each of the 20 field accesses, 40 more (ISA).

## Loop 5: a LIBGFX pixel loop (`line_cpu` and `advance` in `system/libgfx/line.c`)

The CPU line stepper, used when the Blitter cannot take a line, costs about 520 clocks a pixel by
the cost table for an in-clip pixel on the x-major path: the loop and four clip compares about
120, `gfx_pixel_address` 83 with its call, `gfx_plot` 83 with its call, the length decrement
36 (`DUP; ROT; STORE`) and `advance` about 170 with its call. In `advance` the condition
`job->error > 0 || (job->error == 0 && job->step_y > 0)` becomes values that are then tested:

```
LDL job  LIT 124  ADD  LOAD  LIT 0  GT  JZ +1  JMP yes
LDL job  LIT 124  ADD  LOAD  LIT 0  EQ  JZ no1
LDL job  LIT.long 84  ADD  LOAD  LIT 0  GT  JZ no1
LIT 1  JMP t1      no1: LIT 0      t1: JZ no2
yes: LIT 1  JMP t2      no2: LIT 0      t2: JZ skip
```

As jumps, the false path takes 3 compares and 3 `JZ`, about 25 clocks instead of 54. Each
`job->f += v` adds a `SWAP` before its `STORE`. The global `gfx_state` field is reached by
`LIT.long gfx_state; LIT 56; ADD`, where the relocation could carry the offset. With the three
calls inlined (`advance` is static in the file; `gfx_plot` and `gfx_pixel_address` are in
`logic.c` and `raster.c`, separate objects today), jumping code and the operand-order fixes, a
pixel is about 340 clocks, 35 % less.

## Loop 6: the Lisp write barrier and GC shade (`system/lisp/gc.c`, `heap_bits.c`)

In the REPL bench, `lisp_store`, `lisp_gc_shade`, `shade_region` and `lisp_bitmap_has` are the four
hottest functions, about 15.3 M of the 56.1 M clocks (27 %), and `lisp_header_region` and
`lisp_bitmap_set` add about 1.4 M. `lisp_store` is called 44,331 times, `lisp_gc_shade` 49,626
times and `lisp_bitmap_has` 61,021 times. `lisp_bitmap_has` is one expression, measured at 76
clocks in the callee and 8 for the call:

```
ENTER 13  STL i 5  DUP 1  STL w 5  LDL i 4  LIT 5  SHR  LIT 2  SHL  ADD  LOAD 4    words[i / 32]
LIT 1  LDL i 4  LIT 31  AND  SHL  AND                                              & (1 << i % 32)
LIT 0  EQ 2  LIT 0  EQ 3                                                           != 0
LIT 0  EQ 2  LIT 0  EQ 3                                                           to bool, again
LEAVE 9  RET 7
```

27 instructions. Inlined, with the arguments left on the stack and `(w & (1 << n)) != 0` as
`(w >> n) & 1`:

```
SWAP 3  OVER 1  LIT 3  SHR  LIT -4  AND  ADD  LOAD 3.4  SWAP 3  LIT 31  AND  SHR  LIT 1  AND
```

14 instructions and about 20 clocks against 84. `lisp_store` is 11 instructions and 67 clocks, of which the
`STORE` is 3 and the rest frame, argument and return traffic. `lisp_gc_shade`'s first test,
`(tag != 1u && tag != 2u) || world->heap == NULL`, builds three 0/1 values and tests them, about
40 clocks where jumping code (`LDL tag; LIT 1; SUB; JZ ok; ...`) takes about 15. These are all in
the one LISP unit, so an inliner sees them. Inlining `lisp_bitmap_has`, `lisp_store` and the
shade call and emitting the condition as jumps would cut the barrier from about 370 to about 190
clocks a store, about 8.4 M clocks, 15 % of the REPL form.

## Stack-exchange instructions

The owner's proposal, flagged for the ISA rework: make deep stack access cheap, as `FXCH` does
on the x87, so a one-pass compiler can keep locals in the 64-entry buffer without whole-program
analysis or profile-guided layout. The operations: `XCH n` swaps TOS with depth n, `PICK n`
reads depth n from the buffer, `PUT n` stores TOS into depth n and pops it, and the 1-microword
`SWAP` that native-v6 already allows.

**Today's `PICK` is the wrong tool.** It forms `DSP + 4n` and does a `LOAD`, so the coherence rule
of ADR 0009 first writes back every on-chip entry at or below that home. It costs 10.9 clocks
in the DUEL frame and empties the buffer below it, so fix 2 can use only `DUP` and `OVER`.

**FPGA cost.** The buffer is asynchronous LUT RAM read on the execute edge (ADR 0009 and the FPGA
plan), already read at TOS and NOS. Depth n is entry `top − n`, one more read address. A third
read port is one more 64 × 32 copy of the LUT RAM, about 2 Kbit, or a mux on the NOS port's
address. With one write port, `PUT n` is one write and a pop, and `XCH n` is two writes. Assumed
costs: `PICK n` and `PUT n` 1–2 clocks, `XCH n` 1–3 (1 with a second write port), `SWAP` 1. An
entry deeper than the k on-chip entries takes the existing fill path, 3 edges per entry.

**Hand versions** keep the hot locals in the top entries, with assumed `PICK` = `PUT` = `XCH` =
c clocks, c from 1 to 2 (to 3 for `XCH`):

| Loop | Today | Fix 2 (depths 0–1 only) | Stack exchange |
| --- | ---: | ---: | ---: |
| Walk, clocks per instruction | 66 | 48 | 43–45 |
| `memcpy` word loop, clocks per word | 62 | about 50 | 30–40 |
| Relocation check, clocks per entry | 920 | about 890 | about 710 (about 550 with fixes 1 and 3) |
| Lisp write barrier, clocks per `lisp_store` | about 370 | about 350 | about 185 (about 120 with fix 1) |

- **Walk.** The stack holds `forms end p`. The loop is `DUP PICK 2 ULT JZ`, `DUP LOADB LIT 1 SHL
  PICK 3 ADD LOADHS`, `OVER LIT 1 ADD LOADB GT JZ`, `LIT 2 ADD JMP`: 20 instructions, 41 clocks
  plus two `PICK`s. It beats fix 2 by only 2–4 clocks, since fix 2 already holds `p`. The gain is
  `end` and the table base, which fix 2 must reload with an `LDL` and a `LIT.long`.
- **`memcpy`.** The stack holds `dw sw n`. `LIT 3 OVER ULT JZ`, `PICK 1 LOAD PICK 3 STORE`,
  `LIT 4 SUB`, `XCH 1 LIT 4 ADD XCH 1`, the same for `dw` with `XCH 2`, `JMP`: 23.5 clocks plus
  two `PICK`s and four `XCH`es. Three live induction variables are where fix 2 cannot follow.
- **Relocation check.** Per entry, `LDL` is 229 clocks (about 56 loads), `STL` 94 (19 stores)
  and `ENTER` plus `LEAVE` 71. The loop carries 7 hot values (`r`, `i`, `count`, `previous`,
  `length`, `type`, `symbols`). With those and the callees' arguments in the top 8, and
  `object` and `in_text` left in the frame, about three quarters of the loads and stores become
  `PICK` and `PUT` (−160), and the callees need no `ENTER` or `LEAVE` (−50).
- **Lisp barrier.** Per store, 3.9 calls lose `ENTER` and `LEAVE` (−86), about 10 argument
  `STL`s go because the arguments stay where the caller pushed them (−49), and about 20 `LDL`s
  become `PICK`s (−52).

**How much of the 21–39 % is reachable.** Of the `LDL` and `STL` clocks at hot addresses, the
functions with frames of at most 4 slots carry 47–76 %, those of 5–8 slots 24–53 % (loader, DUEL
and console), and those above 8 slots only about a quarter of the REPL's. With 2–4 temporaries
on top, depth 12 covers nearly all of it. At c = 1–2 an `LDL` saves 2.1–3.1 clocks and an `STL`
3–4, so 45–65 % of the `LDL`/`STL` clocks are reachable. Add half to four fifths of `ENTER` and
`LEAVE` for frames that live on the stack, less a `LIT 0` per slot to open the frame and a drop
per slot to close it. That gives fix 7's row: about 16–23 % plus 2–3 % on the loader, and about
9–14 % plus 9–14 % on the DUEL frame. Address-taken locals (`&ch` in `cons32_putc`) and structs
stay in the frame. Spills limit it: at 6–12 entries a frame, the 64 entries hold 5–10 frames. A
deeper chain, such as the REPL's interpreter, spills and refills at 3 edges an entry, about what
the `STL` and `LDL` cost. So the REPL's range is the lower one, and nothing becomes slower than
today.

**What the one-pass compiler still needs.**

- Static stack-depth tracking per function. Each local's depth is its slot plus the temporaries
  above it, at every instruction and every join. The loop-cache verifier
  (`compiler/loop_stack_*.c`) already checks depths at joins, for one local. Calls, `switch`
  tables, `break` and early returns must leave equal depths, and each return clears the
  locals under the result (`XCH` and drops).
- An ABI amendment. [c-calling-v1](../../spec/abi/c-calling-v1.md) says a function's part of the
  data stack is empty between statements. The cached loop local is already an exception.
- Interrupts and task switches preserve the logical data stack already, so they preserve the
  locals. Trap reason 2 comes earlier, because the stack is deeper.
- The debugger reads locals from frame slots. It would need a per-PC depth table to find a
  local, and to keep DSP alone while stopped. This is open, as for `--cache-loop-locals`.

So the instructions do what the owner says: with them, a one-pass compiler with local depth
bookkeeping reaches most of what a register allocator would, without whole-program passes.
Without them (fix 2), it reaches only the one or two locals nearest the top.

## What each fix needs

1. **Inliner.** Inline a call whose callee is visible in the same compile, has no address-taken
   locals and is under a size limit, binding parameters to fresh caller slots (later, left on the
   stack). Keep the out-of-line copy for exported and address-taken functions. The existing
   `--inline-static-leaves` covers one parameter, one return expression and no memory access,
   and only in native images. To reach the kernel and LIBGFX, build each as one
   `--compile-all -c` unit, as `build/system-objs/LISP.o` already is. Today `kernel_lock`,
   `elf_text_long`, `gfx_plot` and `gfx_pixel_address` are in other objects than their callers.
   Risks: code size, stack depth, the debugger's line and frame view, and the frame-walk
   assumptions of the profiler.
2. **Stack-resident locals.** First, the loop case: extend `--cache-loop-locals` to ELF objects,
   to pointer locals and to the walk's shape, and verify the stack depth it adds, as it does now.
   Then the general case: forward a value stored and reused in the same block with `DUP` or `OVER`,
   drop the `STL` of a temporary used once, and consume arguments from the stack in leaves (an
   extended `--frameless-leaves`). On this ISA only depths 0 and 1 are cheap (`PICK` is 11 clocks),
   so the reachable share is well below the LDL+STL ceiling. Risks: interrupts and task switches
   preserve the data stack already; the debugger's view of locals and the stack-depth limit are
   the open points.
3. **Peepholes and condition codegen.** All adjacent-instruction rules, in `compiler/peephole.c`,
   plus generating `&&`, `||`, `!` and comparisons in a condition as jumps to true and false
   labels, and evaluating a store's value before its address (C leaves the order unspecified).
   Each rule needs a test program that exercises it, as the pass requires.
4. **Frames in microcode** (ISA owner). `ENTER` runs 11 microwords of checks and `LEAVE` 7 plus a
   load. A leaner pair, or a combined call-and-enter, at about 11 clocks saved a call, is worth
   −8 % on the REPL and −9 % on the DUEL frame. `STL` in two microwords saves 1 clock each,
   −2.7 % on the REPL and −2.6 % on boot.
5. **Branches** (ISA owner). `JNZ` lets the compiler put rare exits on not-taken branches and
   rotate loops. A fused compare and branch saves the 0/1 result of `EQ`, `ULT` and `LT`.
6. **Displacement addressing** (ISA owner). Field and element access is `LIT k; ADD; LOAD` today.

No fix above changes an observable result or the calling convention of an exported function.
Fixes 4 to 6 change the ISA or the microcode and belong to the ISA rework.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
