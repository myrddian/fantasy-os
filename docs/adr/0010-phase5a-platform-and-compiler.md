<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0010 · Phase 5a: platform groundwork and the C/HolyC32 compiler

**Status:** Accepted. Platform and compiler implemented. Amends [0009](0009-cpu-v1.md) with one additive interrupt input. Amends [0007](0007-native-stack-machine.md) with native ISA v2 and [0008](0008-personal-computer-devices.md) with text mode, an interrupt controller, a larger disk and character input. Amends [0006](0006-phase2-memory.md) with 16 MiB of RAM.

## Context

Phase 5 turns CONS-32 into a machine that boots into its own environment and develops software on itself, the TempleOS way. It has six steps:

| Step | Project |
| --- | --- |
| 5a | Platform groundwork and the compiler (this ADR) |
| 5c | Kernel |
| 5d | Self-hosted compiler and the HolyC32 REPL |
| 5e | Common Lisp subset |
| 5f | Interop and development tools |

The owner decided the following:

- HolyC32 is the systems language. It is platform-specific, HolyC-flavoured and tied to this machine with no hardware abstraction, and it is an easy way into C.
- Lisp, a Common Lisp subset, is the application language.
- One compiler accepts **standard C by default** and **HolyC32 behind a flag**. On the machine itself, HolyC32 is the language. C remains the system's one standard systems language.
- The compiler is a maintained product. It runs on the host as a cross compiler now and stays useful after the machine self-hosts.
- The compiler is **written in the C subset it compiles**. It is built with the host's C compiler today and compiles itself on CONS-32 in 5d. There is one source tree for the cross compiler and the native compiler.
- Preemptive multitasking needs a hardware interrupt. A small additive CPU amendment is acceptable because real hardware needs it.
- Memory protection stays off. Lisp's safety comes from tags. The memory map stays MMU-ready.
- Graphics beyond a basic text mode is a later phase.

The v1 native ISA cannot host a compiled C-like language. It has no byte access, no calls through pointers, no shifts, multiply or divide, no signed comparison and no stack frames. The CPU hardware already provides all of these to microcode. Only the native microprogram omits them.

## Decision

Phase 5a delivers two things. The first is the platform: an interrupt input, native ISA v2, a text-mode display, an interrupt controller, a larger disk and RAM, and console access for hosts and agents. The second is the first working version of the compiler, which turns C and HolyC32 source into native images that run on that platform.

### Goals

- Hand-written native programs can print to a text screen, take timer interrupts and return from them, read and write bytes, and call through function pointers. Existing native v1 programs still run unchanged.
- The compiler builds on the host with clang, using `-std=c99 -Wall -Wextra -Werror -pedantic` and no host-specific extensions. It compiles a C test suite and HolyC32 programs into images that produce the expected output on CONS-32.
- **Self-hosting readiness.** The compiler accepts its own source in C mode and emits a valid native image for it. Running that image needs the 5c kernel, so the stage-2 build is a 5d goal.
- An agent can use the machine through MCP: type text at the console and read the screen back as text.

### Non-goals and anti-goals

- No kernel, file system, scheduler or REPL. Those are 5c and 5d.
- No floating point and no 64-bit integer types in this phase. The compiler rejects them with a clear message.
- No object files or linker. The compiler takes every source file of a program at once and emits one image, as TempleOS compiles whole programs.
- No graphics API beyond what text mode needs. The framebuffer keeps working as today.
- **Failures even if everything works:**
  - The compiler's own source drifts outside the subset it accepts, which would break 5d.
  - HolyC32-only syntax leaks into C mode, which would break standard C.
  - The interrupt amendment grows into a CPU redesign.

### CPU amendment: one interrupt input

This is additive to CPU v1, using encodings that ADR 0009 reserved. It becomes ABI v6.

- **The interrupt input.** The CPU gains one input, `IRQ`, sampled from the interrupt controller. It also gains one state bit, `IE` (interrupts enabled), which reset clears.
- **When the interrupt is taken.** It is taken only at a NATIVE dispatch boundary, when `IRQ` and `IE` are both set. In place of dispatching the next opcode, the sequencer enters **vector 6**.
- **What entering vector 6 does.** The opcode is not consumed, NPC still points at it, and hardware clears `IE`. Every native instruction therefore completes or never starts, with nothing between. This uses the same boundary and the same "never suppress the retiring microword" rule as vector 5 (rulings R3 and R11).
- **Microcode control of `IE`.** An M-space destination sets `IE` from bit 0 of the result, using reserved destination value 26. An M source reads it, using reserved source value 27.
- **New state.** Snapshots, the observe API and the specs gain `IE` and the latched `IRQ` sample. Nothing else in the sequencer, pipeline or timing changes.

The task switch itself is native and kernel work, not hardware.

- **Spilling the stack buffer.** A LOAD of the TOS home address already writes back and drops every on-chip entry through the coherence rule. Microcode can therefore spill the stack buffer before changing DSP, with no new hardware.

### Native ISA v2

Native ISA v2 is a superset of v1, written in microcode. Opcodes 00–17 are unchanged, and new opcodes start at 18. C32N images gain version 2. A v1 image keeps the v1 memory layout and runs unchanged. The new opcodes fall into these groups:

| Group | Instructions | Notes |
| --- | --- | --- |
| Memory | Byte and halfword loads and stores, signed and unsigned | Byte access uses the hardware's LOADB/STOREB. Halfwords are a word access plus extract, or a read-modify-write |
| Arithmetic | SHL, SHR, SAR, MUL, signed and unsigned DIV and MOD, NEG, NOT | MUL is native. Divide is a microcode loop. Divide by zero traps with a new reason |
| Comparison | Signed less-than, greater-than and less-or-equal | Raw 0 or 1 results, as in v1 |
| Stack shuffles | OVER, ROT and PICK n | For expression code generation |
| Calls and frames | CALLI (call through a pointer on the stack), JMPI (computed jumps for switch tables), ENTER n and LEAVE, and frame-pointer-relative LOAD, STORE and address-of | Locals live in frames on the return stack. Taking a local's address yields a real RAM address |
| Interrupts | EI, DI, IRET, and a way to set the native interrupt handler address | Vector 6 pushes NPC and enters the handler. IRET restores NPC and IE |
| Task context | Native read and write of DSP, RSP, the four stack limits and bases, the frame pointer and IE. Native "spill the data-stack buffer" | Included in v2 so the 5c kernel can switch tasks without an ISA v3. An interrupt handler runs on the interrupted task's stacks, and the kernel switches them |

The builder chooses the exact opcode numbers, encodings, trap reasons and the v2 memory layout, within these limits:

- The C32N v2 header records the layout version.
- Frames need far more than v1's 64 KiB return stack.
- C programs need a growing heap for malloc.

### Memory and devices

- **RAM: 4 MiB → 16 MiB at `00000000–00FFFFFF`.** The self-hosted compiler and Lisp need room. The ROM, the device range and the wait states are unchanged. This is bus memory v2.
- **Block medium: 128 KiB → 8 MiB, which is 16,384 sectors.** A whole source tree, TempleOS-style, must fit on it. The register interface is unchanged, and the LBA range grows.
- **Text mode**, in the free device range above the mailbox:
  - **Layout:** a grid of 80 × 30 cells, each glyph 8 × 16 pixels, filling 640 × 480.
  - **Cells:** each cell is a character byte plus an attribute byte holding 16 foreground and 16 background colours, taken from palette entries 0–15.
  - **Character set:** cell bytes follow **code page 437**, which provides box drawing, blocks and symbols for text UIs and roguelikes. Character events carry Unicode code points from every host, and the guest maps them to CP437 for display. `console_read` maps CP437 cells to Unicode.
  - **Font RAM:** 256 glyphs of 16 bytes each. It is programmable, so games can redefine tiles.
  - **Registers:** a mode register (framebuffer, text, or text over framebuffer), cursor position, and cursor shape and blink.
  - **Rendering:** the host presentation (desktop, monitor PPM export) composes the text plane. The guest does not draw glyphs with the CPU.
  - **Boot font:** reset loads a default 8 × 16 font into font RAM. The font must be original work or carry a recorded permissive licence, per the [provenance rules](../provenance/sources.md).
- **Interrupt controller.** It has pending, enable and acknowledge registers. The sources are the two timers, input (FIFO not empty), disk completion and the inbound mailbox. `IRQ` is any enabled pending source.
- **Character input.** The input FIFO gains a character event type carrying a Unicode code point, alongside the keyboard scancode events. The desktop forwards SDL text input as character events. Programs that read text no longer map scancodes themselves.
- **Snapshots.** These changes require snapshot format v4, with a device payload that includes the 8 MiB medium, text RAM, font RAM and interrupt-controller state, plus CPU block v2.

### Console access for hosts and agents

- MCP gains `console_type`, which queues a string as character events, and `console_read`, which returns the 80 × 30 text grid as lines plus the cursor position.
- The monitor can export the text grid as plain text alongside the existing PPM.

### The compiler

**One program with two dialects.** C mode is the default. HolyC32 mode is selected by a flag. C mode accepts a freestanding C99 subset: everything except floating point and 64-bit integer types, plus a real preprocessor. HolyC32 mode is a superset of C mode:

| Group | Features |
| --- | --- |
| Types and keywords | `U8`, `I8`, `U16`, `I16`, `U32` and `I32` as built-in type names. `class` as the struct keyword |
| HolyC conveniences | A bare string statement prints: `"score %d\n", score;`. Default arguments. `switch` with case ranges. Calling a no-argument function without parentheses |
| Top-level statements | Statements may appear at file scope and run top to bottom. This is the basis of the 5d REPL |
| Platform features | Device registers declared as typed memory at fixed addresses. Interrupt-handler functions. Inline native instructions (`asm { … }`). Intrinsics for tagged words, so HolyC can build and inspect Lisp objects. In 5a these wrap only the v1 scheme (tag, fixnum box and unbox, cons, car, cdr). The full Lisp object layout is decided in 5e and can add intrinsics without changing the language |

**Dialects, files and entry.**

- The dialect is chosen **per file**: `.c` files are C, and `.HC` files are HolyC32 (TempleOS's extension). The flag forces a dialect for every file.
- One program may mix both dialects. HolyC32 files see C declarations. C files see only standard C.
- The CONS-32 platform header is plain C, built on `volatile` pointers, so C programs can use the devices. HolyC32 adds its typed-device syntax on top.
- **Program start:**
  - The top-level statements of every file run in the order the files are given.
  - Then `main` is called, if one is defined.
  - A C program is simply all `main`. A HolyC32 program may have no `main`, as in TempleOS.

**Errors.** The compiler gives clear, friendly diagnostics with file, line and column. Being "an easy way into C" depends on it.

**Structure.** A tokenizer and preprocessor feed a parser, which builds a typed syntax tree. Semantic checks follow, then code generation for the native stack ISA, then a small peephole pass, then the image writer.

- The structure is plain on purpose. The same source must later compile itself on CONS-32.
- The compiler's own source uses only the C subset it accepts, plus the freestanding runtime below. It touches the outside world only through a small portability layer:
  - read a file
  - write the image
  - print a diagnostic
  - fatal exit with a status

  The host version of that layer uses stdio and `exit`. The machine version comes in 5c.
- **Memory.** The compiler allocates from arenas built on the runtime's `malloc` and never frees individually. That suits a compiler and a small machine alike.
- **Fatal errors** go through the portability layer's exit. The compiler needs no `setjmp`.
- **Self-check build.** The 5a self-check compiles the compiler with a **stub portability layer** whose functions trap. The resulting image must build and validate. As implemented, `make compiler-selfcheck` also runs the image: it starts, and `main` runs until the stub's `abort` halts it with TOS `DEADBEEF` at the first host request. Compiling real input on the machine waits for 5c.

**Freestanding runtime.** The compiler ships the runtime every program links against. It is written in C, so both dialects can use it:

| Part | Contents |
| --- | --- |
| Startup | The stub that runs top-level statements and then `main` |
| `string.h` | `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strchr` |
| `stdlib.h` | `malloc`, `free` and `realloc` on the v2 heap, plus `abort` |
| Printing | The formatted-print helper behind HolyC's print statement |
| Headers | `stdint.h`, `stddef.h`, `stdbool.h`, `stdarg.h` and `limits.h` |
| Platform | The CONS-32 platform header |

The full libc is not included.

**Placement in the repository.**

- The compiler is a new top-level `compiler/` tree, written in C, built by the Makefile with the host C compiler, and tested by `make test`.
- It falls under the coding standard's C rules and file-size limits, except where the subset requires otherwise.
- AGENTS.md's split between C hardware code and Odin host code gains a third category: **CONS-32 software written in C or HolyC32**. That category covers the compiler and, later, the kernel and runtimes.

### Testing

- **Platform:**
  - component tests for the interrupt amendment (taken only at the boundary, `IE` semantics, snapshot round trips mid-interrupt)
  - device tests for text mode, the interrupt controller and character input
  - native ISA v2 tests by opcode, including the divide-by-zero trap
  - All v1 native tests continue to pass. Tests that relied on `00400000` being unmapped move to an address still unmapped under 16 MiB of RAM
- **Compiler:**
  - a C test suite of small programs, each checking its result through the mailbox or the text screen
  - HolyC32 dialect tests
  - diagnostic tests for errors in rejected source
  - a self-check that the compiler compiles its own source in C mode without errors
- **End-to-end:** a HolyC32 program prints to the text screen, counts timer interrupts and echoes typed characters, driven through MCP `console_type` and `console_read`.

## Consequences

- ABI v6, bus memory v2, mmio v2, native ISA v2, C32N v2 and snapshot v4 are new versions. The 5a branch reviews them together.
- The repository gains a C code base that will itself run on CONS-32. Its portability rules are as binding as the hardware model's determinism rules.
- Snapshots grow to about 25 MB, mostly RAM and the disk medium. Monitor save and restore stay bounded and atomic.
- The kernel (5c) can be written in HolyC32 and compiled by this compiler from day one. 5d then mostly ports the compiler's portability layer and adds the REPL.

## Alternatives

| Alternative | Why not |
| --- | --- |
| Compiler written in Odin, like the other host tools | Two compilers to maintain, because 5d would rewrite it in HolyC32 |
| Starting from an existing small compiler such as chibicc (MIT) | Fastest route to C conformance, but outside code, dependent on libc and floats, and not shaped around HolyC32 |
| Cooperative multitasking only | No hardware change, but one runaway loop freezes the machine, and real hardware needs interrupts anyway |
| Microcode "sequence breaks" polling a timer on every taken branch | Keeps the CPU untouched, but costs every program about 10% on tight loops |
| Drawing text with the CPU into the framebuffer | Scrolling a full screen would cost about 2.4 M clocks per frame at v1 speed. A text plane costs nothing |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
