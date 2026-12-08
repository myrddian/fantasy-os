<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0016 · Memory layout: fixed ends, one pool in the middle

**Status:** Accepted. Implemented in [Plan M1](../superpowers/plans/2026-11-27-memory-m1-layout.md). Written from the owner's design in conversation. Items marked *ruling* were decided by the writer and accepted by the owner with the ADR. It replaces the region model of [ADR 0011](0011-phase5c-kernel.md) ("The builder sets the region boundaries within 16 MiB") and the fixed v2 layout of [native ISA v2](../../spec/isa/native-v2.md#memory-layout).

## Context

The kernel memory map of `spec/abi/kernel-v1.md` cuts the 16 MiB of RAM into fixed regions, sized in Plan C1 before any large program ran:

| Range | Size | Use |
| --- | --- | --- |
| `00000000–003FFFFF` | 4 MiB | Kernel image, BSS, system heap, info block at `003FFF00` |
| `00400000–007FFFFF` | 4 MiB | Shim block, then program code |
| `00800000–00BFFFFF` | 4 MiB | Page pool, task heaps only |
| `00C00000–00DFFFFF` | 2 MiB | Pair heap, reserved for Lisp, empty |
| `00E00000–00FFFFFF` | 2 MiB | 64 data-stack and 64 return-stack slots |

These are segments with no segment management. The owner's example: a 16 MiB machine cannot run an 8 MiB game, because no heap can exceed 4 MiB and no program's code can exceed 4 MiB, however empty the rest of RAM is. Utilities U2 hit the same wall: CC and LD each ask for 3 MiB of the 4 MiB pool, so they cannot run together.

The hardware does not force this split:

- Devices are at `F0000000` and above, and ROM at `FFFE0000`. RAM is `00000000–00FFFFFF`. Everything between `01000000` and `EFFFFFFF` is unmapped, so RAM can grow on a larger board without moving any device.
- The loader already relocates every program, so code can go anywhere.
- Task stacks are context registers that the kernel writes on every switch.

The fixed addresses that do exist come from the native v2 power-on layout. The data stack is at `00E00000`, the return stack at `00F00000`, and the `CONS` pair heap ends at `00E00000` (A9), which `WRCTX` cannot change. Bus memory v2 also names `01000000` as the unmapped test address. On a board with more than 16 MiB, these would sit in the middle of RAM and split it again.

The owner decided:

- **Fixed things at the two ends, everything movable in between.** The shims sit at address 0. The OS and the stacks sit at the top of RAM. Programs go in the space between, and heaps take whatever is free.
- **No memory guard for now.** Protection, including trapping NULL accesses, waits until the system gets an MMU, and is designed then.

## Decision

### The layout

RAM is `00000000` to `RAM_TOP − 1`, where `RAM_TOP` is the RAM size the hardware reports (16 MiB, `01000000`, on the reference board). From the bottom up:

| Range | Size | Use |
| --- | --- | --- |
| `00000000–00000FFF` | 4 KiB | **Null page.** Holds nothing. The kernel fills it with `FFFFFFFF`, so a call through a NULL function pointer traps with reason 8 |
| `00001000–000010FF` | 256 B | **Info block**, the one fixed address a debugger needs, moved from `003FFF00` |
| `00002000–00003FFF` | 8 KiB | **Shim block**, 1,024 shims of 8 bytes, moved from `00400000` |
| `00004000` up to the kernel | the rest | **The pool**, in 4 KiB pages. Program code and task heaps |
| below the stacks | kernel size | **Kernel:** image, BSS, then a system heap of fixed size |
| `RAM_TOP − 2 MiB` to `RAM_TOP − 1` | 2 MiB | **Stack slots:** 64 data-stack slots, then 64 return-stack slots, 16 KiB each, as today |

The top region's order, from `RAM_TOP` down, is: return-stack slots, data-stack slots, kernel. So the stacks keep the native rule that they grow down toward their limits, and only the RAM size moves them.

The shim block is the kernel ABI: every program reaches the kernel through it. Because it starts at a fixed low address, the ABI is the same on every board, whatever the RAM size. The first shim is at `00002000`, not 0, so no shim address can equal NULL.

### The pool

- **One pool.** Every page from `00004000` to the kernel's first byte is in one page pool. On a 16 MiB board this is about 12.8 MiB: the kernel image is about 100 KiB today, plus its BSS and a 1 MiB system heap.
- **Two-ended allocation (*ruling*).** Program code takes the lowest run of pages that fits. Heap runs take the highest. Code and heaps then grow toward each other and do not interleave, so large free runs last longer. With no MMU nothing can move once placed, because pointers are raw addresses, and this order is the main defence against fragmentation.
- **Code blocks are page runs (*ruling*).** A program's code block is rounded up to whole pages, at most 4 KiB lost per program. Small blocks for the REPL and Lisp redefinition are a Phase 5d and 5e question, settled there.
- **Program files are read into the pool,** into a temporary run that is freed after loading. Today `TaskRun` reads the file into the system heap first, which would cap a program at the system heap's size.
- **The kernel hands out pages, nothing smaller.** For a program, the kernel's only memory job is runs of 4 KiB pages. It never allocates bytes on a program's behalf. `malloc` is the program's business (see [program heaps](#program-heaps)).
- **Failures explain themselves.** `MemInfo` reports the largest free run besides the totals. An allocation that fails because the pool is fragmented, rather than full, can then be told apart.

### Program heaps

The owner decided: the kernel allocates pages, and `malloc` in each program manages its own pool on top of them. A program then starts with a small heap and grows only as it needs to, and the kernel sees a few large runs per task instead of many small ones, which keeps fragmentation in the shared pool down.

- **Two new kernel calls.** `U32 PagesTake(U32 pages)` gives the calling task a run of pages from the heap end of the pool and returns its base, or 0 when no run fits. `U0 PagesGive(U32 base)` returns a whole run the task took. The kernel records each run against its task and frees every one still held when the task ends, however it ends. A base that is not one of the task's runs ends the task with an error code the plan assigns. The names are provisional and settled in the plan.
- **The first run.** At start, the task's first run is `heap_pages` or the program's `__cc_heap_pages`, as today, 16 pages (64 KiB) by default. A heap request becomes a starting size, not a ceiling: a program that asks for little still grows. CC and LD can drop their 768-page requests once the plan measures how they grow.
- **A buddy allocator per task (*ruling*).** `malloc`, `free`, `calloc` and `realloc` run a binary buddy allocator over the task's runs. Each run is an arena. An arena of any page count is split into power-of-two roots, so 768 pages are a 512-page and a 256-page root. A block is a power of two from 16 bytes up to its root's size, with an 8-byte header holding its order, so every block is 8-byte aligned. Block addresses are computed from the root's base, so a root needs no alignment beyond its page. A freed block merges with its free buddy, and so on up.
- **Arenas grow by doubling.** When no free block fits, the allocator takes a new arena from the kernel, twice the size of the last one: 64 KiB, then 128 KiB, 256 KiB and so on, up to 1 MiB, and then 1 MiB at a time. A task's heap of N bytes therefore needs about log₂ N runs, not N / 4 KiB.
- **Large blocks get their own run.** A request larger than half the largest arena, over 512 KiB, takes a run of exactly the pages it needs, which `free` returns to the kernel at once. A large allocation then wastes less than 4 KiB instead of up to half its size.
- **Empty arenas go back.** When every block of an arena other than the first is free, the allocator returns it with `PagesGive`, so a task that shrinks gives memory back to other programs.
- **The cost of buddy.** Rounding to a power of two can waste up to half a block. A 20-byte request takes 32 bytes. The ruling accepts that for the cheap splits and merges and the bounded fragmentation inside a task. A size-class allocator for small objects can replace it later without changing the kernel calls.
- **The kernel's own system heap keeps the current allocator.** It is one fixed range and does not grow.

### The kernel

- **The kernel sits at the top (owner's choice; the boot stage is a *ruling*).** Its address depends on the RAM size, so it can no longer be a C32N image linked to run at address 0. The kernel becomes an ELF program object, linked by the kernel loader's relocation rules. A small **boot stage** is the C32N image that the host loads at 0. The boot stage reads the RAM size, copies the kernel object it carries to the top region, relocates it and jumps to it. When the boot ROM of [ADR 0015](0015-system-utilities.md) item 6 arrives, it does the same with `/SYS/KERNEL` from disk, and the boot stage is retired. The relocation code is one source shared by the boot stage and the program loader, not a copy.
- **The system heap has a fixed size (*ruling*):** 1 MiB unless the plan's measurements show the kernel needs more. Today it is everything up to `003FFF00`, about 3.7 MiB, mostly unused. It holds only the kernel's own data and data shared on purpose, now that program files no longer pass through it.
- **The kernel overwrites the boot stage.** Once it runs, the boot stage's pages at the bottom become the null page, info block, shims and pool.

### Native ISA v4

- **The power-on layout comes from the RAM size.** The v4 reset microcode reads `RAM_TOP` and sets the default stacks in the top 2 MiB, as the stack slots above. No address in the layout is fixed except 0.
- **The pair heap is no longer reserved.** The v4 layout starts with an empty pair heap: A3, A7 and A9 are equal, so a `CONS` traps with reason 5 until a runtime gives it space. Setting the pair heap pointer and end becomes an ISA addition in Phase 5e, where the Lisp runtime takes its pair heap from the pool. The pair heap therefore stops costing 2 MiB that no program can use.
- **v1 to v3 images are unchanged.** As before, the layout is chosen by the C32N header version, so existing images, snapshots and their timing behave as they do today.

### RAM size (bus memory v5, peripherals v6)

- **A read-only word `RAM_SIZE` at `F005D000`** reports the RAM size in bytes. It is a multiple of 1 MiB, at least 16 MiB. The rest of `F005D000–F005DFFF` is reserved and returns ERROR. Its page is free in peripherals v5, whose Copper and Blitter registers extend the video block at `F005C000`.
- **RAM is `00000000` to `RAM_SIZE − 1`.** The unmapped test address becomes `RAM_SIZE`, the first byte above RAM, instead of the fixed `01000000`. On the reference board it is the same address.
- **The board sets the size.** The emulator takes it as a configuration value, 16 MiB by default. The MiSTer target can report its SDRAM size.

### What changes for software

- **Kernel interface v2.** The memory map, the info block address, `MemInfo` (the largest free run, with the code area folded into the pool) and `TaskMem` change. The core API's names and meanings stay, and `PagesTake` and `PagesGive` are added. Programs find the kernel through `SymLookup` at load, so linked programs do not depend on the shim address and need no change.
- **Debuggers find the info block at `00001000`.** MCP, the host debugger and the tests read it there, and from it find everything else, as today.
- **The heap request of U2 Ruling R3 becomes moot.** With the whole middle of RAM as the pool, CC at 768 pages and LD at 768 pages fit together on the reference board, and with growing heaps both can start small.

### Amendment: the C library is linked into each program (2026-11-27)

M1 built the program heaps as kernel exports: `malloc`, `free`, `realloc` and `calloc` ran in the kernel, kept each task's allocator state in the system heap, and stored an 8-byte header in front of every block. After seeing it, the owner decided:

- **`malloc` is a C library call, not a kernel call.** The kernel gives pages (`PagesTake`, `PagesGive`) and nothing smaller. A program's 64 KiB `malloc` comes from its own pool, and the kernel sees only the page runs that pool takes.
- **The C library is linked into each program.** `ld` links a C library object into every program: `build/libc.o` on the host, `/SYS/LIB/LIBC.O` on the system disk. All of the allocator's code and state live in the program's own memory, so a program that damages its heap harms only itself.
- **No header in front of a block.** The allocator keeps each block's order in a side table, outside the blocks, so an exact power-of-two request fits a block of that size: 128 × `malloc(65536)` fits in 8 MiB.

Consequences for the design above:

- **The kernel exports kernel calls only.** The string functions, the memory functions, `abs`, `exit` and `abort` leave the kernel's export table and come from the C library. The console functions (`Print` and the `cons32_` console calls) stay kernel exports, because the console and its lock belong to the kernel.
- **The first run stays.** The kernel still gives a new task its first run, `heap_pages` or `__cc_heap_pages`. The C library's start code takes it as the first arena.
- **Misuse ends only the program.** A bad `free` makes the C library call `abort`, which ends the task. The kernel's per-task allocator state and its misuse checks are removed, because nothing of the allocator is in the kernel any more.
- **The kernel's own allocator is unchanged.** The system heap keeps `cons32_heap_*`.
- **Every program is linked.** A single-file program is now `cons32cc` then `ld`, as multi-file programs already are. Programs built for M1's kernel must be relinked, and the build does that.
- **Runs follow the code that takes them.** The kernel charges `PagesTake` and `PagesGive` to the program whose code block holds the call's return address, because each program carries its own library and heap. An export that allocates uses its own program's heap and runs whichever task calls it, so a caller's end frees none of them, and a free there never ends the caller. A thread that outlives its program inside a file call holds the program's runs, as it holds the code block, until it ends.
- **The heap lock (2026-11-28).** The C library's heap lock is `ProgramLock`/`ProgramUnlock`, kernel calls, so that moving to a kernel mutex when an MMU arrives changes no program. That move is a future ADR.

## Consequences

- A program can use as much of RAM as is free: an 8 MiB game fits on the 16 MiB board, and more fits on a larger board, when its requests are not just over a power of two. The buddy heap rounds each request and its 8-byte header up to a power of two, so an exact 64 KiB request takes a 128 KiB block, and 8 MiB asked for in 64 KiB pieces needs 16 MiB of blocks and does not fit.
- A board with more RAM needs no software change. Only `RAM_SIZE` differs.
- A NULL call traps, because the null page holds trapping words. A NULL read returns `FFFFFFFF` instead of faulting. A NULL write lands in the null page when its offset is below 4 KiB, and can reach the info block or the shims beyond that. Trapping these waits for the MMU.
- Fragmentation becomes the limit instead of region sizes. It is reported, not hidden, and two-ended allocation slows it. Real compaction needs relocation hardware, an MMU or a base register, and is a separate decision.
- The boot path gains a boot stage until the boot ROM replaces it.
- Every kernel-region and layout constant moves. The kernel, the microcode init, MCP, the host debugger, the disk image's kernel and many tests change in one step. Native v1 to v3 programs are untouched.

## Alternatives

| Alternative | Why not |
| --- | --- |
| Keep the regions, redraw the boundaries | It moves the wall without removing it, and it breaks again on a larger board |
| Give the pool the pair heap only | 6 MiB of heap instead of 4, the same problem one size up, and it takes Lisp's space |
| Kernel at the bottom, above the shims; only the stacks at the top | No relocating boot stage, because the kernel keeps a fixed link address. The owner chose the top instead: the kernel's size then does not set where programs start, and the OS and stacks stay together at one end |
| A microcode guard below the shims now | Dropped by the owner: a register the kernel opens for its own shim writes, a new trap reason and a timing cost on every load and store, for protection that any program could switch off. Protection is designed together with the MMU |
| An MMU now | A CPU and bus redesign. The layout stays MMU-ready: fixed ends and one pool map directly onto pages later |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
