<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0011 · Phase 5c: the kernel

**Status:** Accepted. Implemented: the kernel, the HolyC32 shell and the kernel-aware MCP tools (Phase 5c Plan C2). Amends [0009](0009-cpu-v1.md) with one additive fault vector and [0010](0010-phase5a-platform-and-compiler.md) with catchable native traps, relocatable objects and kernel-aware debugging.

## Context

Phase 5a gave CONS-32 interrupts, native ISA v2, text mode, a 16 MiB address space, an 8 MiB disk and MCP console access. Phase 5b gave it `cons32cc`, which compiles C and HolyC32 into whole-program C32N v2 images. Phase 5c is the kernel that the machine boots into. The HolyC32 REPL (5d) and Lisp (5e) run on top of it.

The owner decided the following:

- **Languages by layer.** The kernel is written in C. Everything above it is HolyC32: the shell, the REPL, the Lisp runtime and programs. C is the standard systems language at the bottom, and HolyC32 is the platform language from the shell up. This refines ADR 0010, which named HolyC32 the systems language.
- **Executable format.** Runtime environments load programs as a subset of ELF32. The kernel is the only linker. TempleOS linked by symbol against one system-wide table, and this keeps that model in a standard container that host tools can read.
- **Boot.** The kernel boots into a console shell with monitor-style extras.
- **Disk.** The file system is FAT-simple, in the spirit of the file systems 8-bit machines used. It has nested directories and files that grow.
- **Scheduling.** Preemptive round robin with a few priority levels, so the shell stays responsive while a game or a compile runs.
- **Kernel interface.** Programs call the kernel directly through its symbol table, and a small core of calls is documented and versioned. Every exported symbol is a **shim**: program → shim → kernel function. The kernel can move a function and update only its shim. The shim block itself can relocate. If memory protection arrives, a core shim becomes a wrapper around a trap.
- **Memory.** Each task has its own heap, freed when the task ends. A system heap holds data that is shared on purpose. Loaded code lives in a separate code area and is always called through shims, so redefining a symbol in 5d or 5e only re-points a shim and the area can be compacted later.
- **Loading the kernel.** In 5c the host loads the kernel image. The disk reserves a boot block, and nothing in the kernel prevents a boot ROM from loading it later.
- **Debugging through MCP.** An agent must be able to drive the machine, debug it, edit its memory and read why a task or the machine crashed. That is how agents test the machine and later write and debug software on it.
- **Catchable traps.** Today every native trap and every `Memory_Error` halts the CPU, so one bad pointer or `1/0` would take down every task. Traps become deliverable to a kernel handler, and `Memory_Error` in native mode enters reserved vector 7. The owner accepted this hardware amendment for the same reason as the interrupt input: real hardware running a kernel needs it.

## Decision

### Goals

- The machine boots the kernel, mounts the disk and shows a shell. From the shell a user lists and changes directories, runs ELF programs, lists and kills tasks, peeks and pokes memory and looks up symbols.
- Several programs run at once under preemption. A task that traps is killed with a crash report and the rest of the system keeps running.
- An agent can do everything the shell can through MCP. It can also step, set breakpoints, read and write memory, list tasks, resolve symbols and read the crash report.
- `cons32cc` produces the ELF objects the kernel loads, and the kernel itself is C compiled by `cons32cc`. The few machine operations the kernel needs (trap handler, context switch, interrupt control, interrupt handlers) are reserved-name builtins in C mode, `__builtin_…` and `__interrupt`, so no HolyC32 syntax enters C.

### Non-goals and anti-goals

- No memory protection, no user and kernel modes and no paging. The memory map and the core interface stay ready for them.
- No REPL, no self-hosted compiler and no Lisp runtime. Those are 5d and 5e. 5c only provides what they will need: loading, the symbol table, shims and the code area.
- No compaction of the code area yet, no networking, no graphics API and no long filenames.
- **Failures even if everything works:**
  - Kernel data structures leak into Odin code beyond the two documented records below.
  - A program calls a kernel function without going through its shim, so the kernel can no longer move it.
  - The trap amendment grows into a CPU redesign, or changes the behavior of an existing v2 image.

### CPU amendment: catchable faults

This is additive to CPU v1 and uses encodings ADR 0009 reserved. It becomes ABI v7.

- **Opt-in.** A new state bit, `FAULT_VECTOR`, clears on reset and is set by microcode through reserved M-space DEST 27. The v1 and v2 microcode images never set it, so their bus errors still stop the machine exactly as before. In the v3 image, `SETTVEC` sets it exactly when a handler is installed.
- **Vector 7.** In native mode with `FAULT_VECTOR` set, a `Memory_Error` enters vector 7 instead of stopping the machine. That covers a microword's own transaction, a consumed poisoned prefetch, and a stack fill or spill that gets bus ERROR. Entering vector 7 saves no state, like the other vectors. Outside native mode, `Memory_Error` faults as before.
- **Fault address.** The CPU latches the bus address of the access that got ERROR. Microcode reads it through reserved M source 28.
- **Instruction address.** The CPU already holds the address of the opcode the last NATIVE dispatch consumed (`ir_address`, observable and snapshotted). Microcode reads it through reserved M source 29, so a trap frame records exactly which instruction trapped.
- **Micro-return reset.** Reserved M-space DEST 28 empties the micro-return stack. Trap delivery writes it, because a trap inside a microcode subroutine, such as the divide loop, would otherwise leave return entries behind and a later trap would overflow them. The v1 and v2 images never write it.
- **Unchanged.** Every other fault (`Dispatch_Missing`, `Dispatch_Overflow`, `Bad_Instruction`, `Micro_Trap` and the rest) still stops the machine. Microcode decides what a trap does, as before.
- **New state.** Snapshots, the observe API and the specs gain the fault-address latch. This is snapshot format v5.

### Native ISA v3: trap delivery

Native ISA v3 is a superset of v2 written in microcode. It adds the instruction `SETTVEC`, which sets a trap handler and the address of a **trap frame** in RAM, and one trap reason, a bus error delivered through vector 7.

- **With no handler set**, every trap halts exactly as in v2. A v2 image behaves identically.
- **With a handler set**, a trap with any reason 1–11 or a bus error delivers to the handler instead of halting:
  - The microcode writes the reason, the address of the trapping instruction, DSP, RSP, FP, the four stack limits and bases, IE and, for a bus error, the fault address into the trap frame.
  - It loads a kernel trap stack that the kernel stored in the same frame, clears IE and continues at the handler.
  - A stack overflow can therefore be handled, because the handler never runs on the stack that overflowed.
- **Double fault.** A trap while the handler is still running, before it marks the frame free, halts the machine, and the trap frame still holds the first trap.
- **Not resumable.** The trapping instruction may have partly taken effect, so delivery is for killing the task or unwinding it. Recovery is the job of the REPL and of Lisp's condition system: they unwind to a known point.
- **Version selection.** A C32N v3 header selects the v3 microcode image. The memory layout is that of v2. The builder chooses the opcode number, the frame layout and whether v2 and v3 share one microcode image.

### Relocatable objects

- `cons32cc -c` writes one **ELF32 relocatable object** per program from all of its source files at once. Whole-program compilation is unchanged from ADR 0010.
- **What the object holds:** sections for code, data and zeroed data, a symbol table and relocations.
- **Relocations.** Native branch, call and literal operands are absolute words, so a single relocation type, a 32-bit absolute word, covers every reference. Defining that type, an `e_machine` value (no official one exists, so an unused value is chosen and recorded) and the subset is a new spec, `spec/abi/elf-v1.md`.
- **Linking.**
  - Undefined symbols are kernel exports. The loader resolves them to shim addresses.
  - Symbols a program exports go into the system symbol table, through shims of their own, so the REPL and Lisp can call them later.
  - The program's entry runs its top-level statements and then `main`, as in ADR 0010.
- **Runtime.** Inside the kernel, the C runtime functions (`malloc`, `free`, the string functions, printing) are kernel exports. A program object carries only its own code, and `malloc` allocates from the calling task's heap.
- **Kernel image.** The kernel remains a C32N image, which the existing `cons32cc` output already builds.

### The kernel

**Shims and the symbol table.**

- A shim is a native `JMP` to the current address of its function.
- The symbol table maps names to shims. Every kernel function a program may call is reached through a shim, and so is every function a loaded program exports.
- **Core interface.** The tasks, memory, file, console and time calls form a documented, versioned list, `spec/abi/kernel-v1.md`. A later kernel keeps those names and their meaning.
- Every other export is available but unversioned.

**Memory.**

- **Replaced by [ADR 0016](0016-memory-layout.md):** fixed ends and one page pool replace these regions.
- The builder sets the region boundaries within 16 MiB and records them in the kernel spec. The regions are the kernel image and its data, a page pool, the code area, and the pair heap reserved for 5e.
- Each task's heap is pages taken from the pool. When the task ends, its pages return to the pool.
- **Amended in Plan C2:** a task's stacks are not pool pages. Each task has one fixed 16 KiB data-stack slot in `00E00000–00EFFFFF` and one fixed 16 KiB return-stack slot in `00F00000–00FFFFFF`, both numbered by the task's slot. The 64 slots of each match the 64-task limit, slot 0 is the idle task's, and the slots are fixed regions of the memory map in `spec/abi/kernel-v1.md`. Fixed slots keep the native stack regions where native ISA v2 puts them and let the kernel bound a backtrace by the slot.
- The system heap serves shared data and the kernel's own allocations.
- Loaded code goes into the code area and is called only through shims.

**Tasks.**

- **Limit.** At most 64 tasks. Each task has a control block, a data stack and a return stack, the last two in its fixed stack slots.
- **Priorities.** There are three: system, interactive and background. The highest-priority ready task runs, and tasks round robin within a level.
- **Preemption.** Timer 0 preempts the running task at the end of its slice.
- **Blocking.** A task can yield, sleep, or wait on console input or the disk, and an interrupt wakes it.
- **Task switch.** It follows the sequence in [native ISA v2](../../spec/isa/native-v2.md#context-registers).
- **Trapping tasks.** A task that traps is killed: its pages are freed, its exported symbols are withdrawn and a crash record is written.

**Disk.** This is a new spec, `spec/disk/fat-v1.md`, a FAT-simple file system on the 512-byte sectors of the 8 MiB medium:

- sector 0 is a reserved boot block with a file-system header
- one allocation table, with an entry for each cluster pointing at the next cluster of its file, small enough to stay in RAM
- a root directory
- subdirectories stored as ordinary files
- 8.3 names

There is no journaling and no long filenames. A host tool, `cons32-disk`, written in Odin like the other host tools, creates, packs and unpacks disk images. Its implementation and the kernel's cross-check each other in tests.

**Shell.** The text-mode shell is a HolyC32 program, `/BIN/SHELL`, which the kernel runs at boot as an interactive-priority task and restarts if it exits. It uses only the kernel's exported interface:

- files: list, change directory, show a file, run a program
- tasks: list and kill tasks
- monitor extras: peek and poke memory, look up a symbol in either direction

Its error messages are as friendly as the compiler's.

### Debugging through MCP

**Machine level.** These work with or without a kernel:

| Tool | Purpose |
| --- | --- |
| `memory_read`, `memory_write` | Read or edit RAM in words or bytes, bounded per call |
| `step_native` | Run to the next native instruction boundary |
| `breakpoint_set`, `breakpoint_clear`, `run_until` | Run until a native PC breakpoint, a halt or fault, or a clock budget |
| `stack_read` | Read the data stack and the frame chain through FP |
| `cpu_inspect` | Gains the trap frame address, the fault-address latch and whether a trap was delivered |

**Kernel level.** These read only two documented, versioned records, defined in `spec/abi/kernel-v1.md` and found through a fixed pointer in low memory:

| Tool | Purpose |
| --- | --- |
| `crash_report` | The last delivered trap: task, reason, PC, fault address, stack top and backtrace. For a machine that halted, it reports the CPU fault instead |
| `task_list` | Tasks, priorities, states and heap pages |
| `symbol_lookup` | Name to address and address to `name+offset`, reading the kernel's symbol table |

The MCP server's tool code splits by responsibility, so no file outgrows the coding standard. The monitor may share the machine-level debug functions. Its CLI is not required to change.

### Testing

- **CPU and ISA:**
  - component tests that native-mode `Memory_Error` enters vector 7 and latches the address, and that the other faults still stop the machine
  - `SETTVEC` delivery for every reason, including stack overflow and a bus error, plus the double-fault halt
  - every v2 image and test still passes unchanged
  - a snapshot round trip with a trap frame in use
- **Compiler:** objects from `-c` are well formed by the ELF subset (checked by a host test and by `readelf` where available), and their relocations resolve to the same behavior as the C32N build of the same program.
- **Kernel:**
  - HolyC32 test programs on the shipped disk image check task switching, priorities, sleep, per-task heap release, ELF loading and shims, file creation, growth and deletion, directories and crash delivery
  - `cons32-disk` and the kernel must agree on the same images
- **End to end through MCP:**
  - boot, list the disk and run a program
  - run a program that dereferences an unmapped address, then read `crash_report`, resolve the faulting PC with `symbol_lookup`, confirm the shell still answers, patch memory with `memory_write` and continue

## Consequences

- ABI v7, native ISA v3, C32N v3, snapshot format v5, the ELF subset, the kernel interface and the FAT-simple disk format are new specifications. The 5c branch reviews them together.
- The kernel becomes the second large body of CONS-32 software and falls under the same portability and size rules as the compiler.
- Programs depend on kernel symbol names rather than addresses. The shim layer, which is one extra `JMP` per call, buys relocation, redefinition and a future protected kernel.
- With faults catchable, the REPL in 5d and Lisp in 5e can report errors instead of losing the machine.

## Alternatives

| Alternative | Why not |
| --- | --- |
| Our own module format, like TempleOS's `.BIN` with a patch table | Smaller, but no host tool can read it, and it reinvents what ELF already provides |
| Source as the executable format, compiled at boot | Needs the self-hosted compiler of 5d. 5c must load programs before that |
| A trap-based system call interface now | Slower and needs a trap path for every call. Shims give the same upgrade path later |
| One shared heap for all tasks | A crashed or careless task leaks forever, and one task's churn fragments everyone's memory |
| Contiguous files like TempleOS's RedSea | Simpler, but files cannot grow in place |
| Letting traps halt the machine | One bad pointer or divide by zero kills every task, and the REPL and Lisp conditions become impossible |
| Catchable traps in microcode only, with no vector 7 | Bad pointers, the most common HolyC bug, would still halt the machine |
| A boot ROM now | Real-hardware boot is not needed to build the kernel. The reserved boot block keeps the path open |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
