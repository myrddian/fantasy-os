<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel interface v2

Kernel interface v2 is [v1](kernel-v1.md) with the memory layout of [ADR 0016](../../docs/adr/0016-memory-layout.md): fixed things at the two ends of RAM and one page pool in the middle. Everything in v1 still applies, except where this file amends it: the crash record, the task table, the symbol table's entries, the errors and every call of the [core API](kernel-v1.md#core-api) keep their names and meanings. v2 adds the [page runs](#page-runs) calls and their error, and the read-only [disk](#disk) call. The kernel gives a program pages only: its heap, `malloc` and its friends, is the [C library](elf-v1.md#the-c-library)'s, linked into the program ([task heaps](#task-heaps)), and the [exports](#exports) are kernel calls only.

The kernel is C, compiled by `cons32cc` into one relocatable [kernel object](elf-v1.md#the-kernel-object) for native ISA v4. The host loads a C32N v4 boot stage that carries it, and the boot stage places it below the stack slots at the top of RAM. Programs reach it only through [shims](#shims), as in v1.

## Memory map

Let `T` be the RAM size, which the kernel reads from `RAM_SIZE` at `F005D000` ([peripherals v6](../devices/mmio-v6.md)). It is a multiple of 1 MiB from 16 MiB to 256 MiB, and `01000000` on the reference board.

| Range | Use |
| --- | --- |
| `00000000–00000FFF` | Null page, every word `FFFFFFFF` |
| `00001000–000010FF` | [Info block](#info-block) |
| `00002000–00003FFF` | Shim block, 1,024 shims of 8 bytes |
| `00004000` to `__kernel_start` | [Page pool](#page-pool), 4 KiB pages |
| `__kernel_start` to `T − 200000h` | Kernel text, data and BSS, then the 1 MiB system heap, rounded up to a whole page |
| `T − 200000h` to `T − 100001h` | Data stack slots: task slot i at `T − 200000h + i·4000h`, 16 KiB each |
| `T − 100000h` to `T − 1` | Return stack slots: task slot i at `T − 100000h + i·4000h`, 16 KiB each |

- **Null page.** It holds nothing. The kernel fills it with `FFFFFFFF` at boot, so a call through a NULL function pointer runs a word with bits 31:8 set and traps with reason 8 at PC 0 ([traps](kernel-v1.md#traps)): the task ends with exit code -1. A read through NULL returns `FFFFFFFF`, and a write lands in the null page, or beyond it in the info block or the shims. Nothing guards them.
- **Shim block.** One 8-byte shim for each of the 1,024 [symbol table](kernel-v1.md#symbol-table) entries. The first shim is at `00002000`, not 0, so no shim address is NULL. The block is at the same address whatever the RAM size, so the kernel ABI is too.
- **Kernel.** The boot stage places the kernel at `__kernel_start` = `T − 200000h − round_up(round_up(text + data + bss, 8) + 100000h, 1000h)`. `__heap_start` is the end of its BSS rounded up to 8, and `__heap_end` is 1 MiB later. The kernel's size does not depend on `T`, so on every RAM it starts the same distance below the top.
- **System heap.** It runs from `__heap_start` to `__heap_end`, and the runtime's allocator manages it. It holds data that is shared on purpose and the kernel's own allocations. Program files no longer pass through it.
- **Stack slots.** As in v1: one data-stack slot and one return-stack slot per possible task, both with the task's slot number, and slot 0 belongs to the idle task. The kernel computes the slot bases once at boot from `T`.
- **RAM.** A buffer may name only RAM, `00000000` to `T − 1`. Every check of v1 that names `00FFFFFF` as the end of RAM uses `T − 1` instead: the buffers of the [file calls](kernel-v1.md#files-and-directories), `ConSize`, the strings of `TaskRunWith` and the out of the [memory queries](#memory-queries).

## Boot

The boot stage clears the kernel's BSS and calls its `__cc_entry`, which calls `_start` ([the kernel object](elf-v1.md#the-kernel-object)). The boot steps are those of [v1](kernel-v1.md#boot), with these changes:

1. Write 0 over the info block's magic, then fill the null page with `FFFFFFFF` and compute the stack slots from `T`. This runs on the native default stacks, whose tops are stack slot 63. The boot stage's pages at the bottom of RAM are dead by then, and become the null page, the info block, the shims and the pool.
2. The fresh context of slot 0 is DS_LIMIT `T − 200000h`, DS_BASE and DSP `T − 1FC000h`, RS_LIMIT `T − 100000h`, RS_BASE and FP `T − FC000h`, and RSP 4 below RS_BASE. On the reference board these are v1's values.
3. Give the allocator the system heap, from `__heap_start` to `__heap_end`.
4. As in v1.
5. Empty the page pool, then follow v1. The console banner shows the kernel release and build
   as `CONS-32 kernel MAJOR.MINOR.PATCH+BUILD`. The kernel reports memory initialization, disk
   mount and scheduler startup. The system heap is sized by the boot stage.

Steps 6 to 8 are those of v1.

## Info block

The info block is 256 bytes at `00001000`, the one fixed address a debugger needs. Offsets 0–39 are as in [v1](kernel-v1.md#info-block), except that the version word is 2. The new words give the memory layout:

| Offset | Field |
| --- | --- |
| 40 | Pool start, `00004000` |
| 44 | Pool end, `__kernel_start` |
| 48 | RAM size, `T` |
| 52 | Shim block start, `00002000` |

The crash record version uses offset 56 in [kernel v4](kernel-v4.md#crash-record-version-2).
Offsets 60, 64 and 68 carry [guest workspace discovery](workspace-v1.md#discovery).
Offset 72, word 18, holds the [console record](kernel-v6.md#the-console-record) of kernel v6.
Offsets 76–255 are zero. The kernel writes the block at boot, the magic last, as in v1.

Host tools find the layout through the info block, never through other constants. They read `00001000` first. When it does not hold the magic, they read the v1 block at `003FFF00` of an older kernel, whose layout is the fixed map of v1. A block with the magic and another version is refused, as is a v2 block whose RAM size is not the machine's, whose pool is not page-aligned, empty or past RAM, or whose shim block is not word-aligned or leaves RAM.

## Shims

Entry i owns the shim at `00002000 + 8·i`, so the first export's shim is at `00002000`. A shim's two words and the rules for withdrawn symbols are those of [v1](kernel-v1.md#shims).

`SymName` treats as the kernel image the addresses from `__kernel_start` to below `__bss_start`. An address in the pool belongs to no symbol, as the v1 code area did ([symbol calls](kernel-v1.md#symbol-calls)).

## Page pool

The page pool is every 4 KiB page from `00004000` up to `__kernel_start`, about 12.8 MiB on the reference board. A page is free or allocated, one bit per page, and the map has room for the pool of a 256 MiB RAM. The pool starts empty at boot.

The pool is allocated from both ends:

- **Code blocks and file buffers** take the lowest run of free pages that holds them.
- **Heap runs** take the top pages of the highest run that holds them.

So code and heaps grow toward each other and do not interleave, which keeps large free runs. Nothing moves once placed, because pointers are raw addresses.

- `U32 PagesAlloc(U32 n)` takes the top n pages of the highest run of free pages that holds them and returns the address of its first page. It returns 0, taking nothing, when n is 0, when n is above the pool's size or when no run of n free pages exists.
- `U0 PagesFree(U32 base, U32 n)` is as in [v1](kernel-v1.md#page-pool), for the v2 pool: base must be a page address in the pool, the n pages must lie inside it and every one of them must be allocated, or the kernel panics.
- [Task heaps](#task-heaps) and [page runs](#page-runs) take their runs from the high end.

## Page runs

A task may hold up to 64 runs of the pool's pages: its heap's [first run](#task-heaps), a program's [argument run](#programs) and those it takes itself.

- **Owner.** Page runs belong to the program, not to the thread that takes them. A task's owner is the program whose code holds its entry, the address `TaskSpawnFn` was given, or for an export's shim the function the shim jumps to: the program task that `TaskRun` created, whose end also ends every task whose entry lies in its code ([programs](kernel-v1.md#programs)). A task whose entry lies in no program's code, such as a kernel function, is its own owner, and so is every program task. `PagesTake` records the run in the table of the **calling program** and `PagesGive` checks it there: the live program whose code block holds the call's return address, the word at FP + 4 of the call's frame ([frames](c-calling-v1.md#frames)), which for a call through a shim lies in the code that called the shim. When no program's code block holds it, as for a kernel function, the calling program is the calling task's owner. The C library is linked into each program, so its page calls name the program whose heap it is, even when the task running it is another program's that called one of its exports. So the 64-run limit is the program's, and a run one of its tasks took may be given back by another. Every such run returns to the pool when its program ends, not when a thread ends, so a task that a second program spawned into the first keeps its runs after the second program ends. A thread's own first run, of its `TaskSpawnFn` heap pages, is its own and returns when it ends. A task spawned through a live export's shim runs the function the shim jumps to, and `TaskInfo` shows that function as its entry, not the shim, amending [v1](kernel-v1.md#tasks-and-time); one spawned through a withdrawn shim keeps the shim as its entry and ends with -10 when it runs. No owner outlives its tasks: a task that outlives its program inside a file call becomes its own owner as the program ends, and holds the program's code block and every run of the program's table, which its call's buffer may lie in, until it ends. `PagesGive` refuses those runs.

- **`U32 PagesTake(U32 pages)`** takes the top pages pages of the highest run of free pages that holds them, as `PagesAlloc` does, for the [calling program](#page-runs), and returns the address of its first page. It returns 0, taking nothing, when pages is 0, when no run of pages free pages exists or when that program already holds 64 runs, its first run and argument run included. The task lives on.
- **`U0 PagesGive(U32 base)`** returns to the pool the run at base that `PagesTake` gave the [calling program](#page-runs). A base that is not one, such as another program's run, the caller's own first heap run or argument run, a run given back already or 0, ends the calling task with exit code -11 (`KERR_BAD_RUN`), and the call does not return. The kernel never panics for it.
- **Ending.** Every run a task still holds, its first run, its argument run and its own, returns to the pool when it ends, however it ends: by `TaskExit`, `TaskKill` from another task, a trap or a bad `PagesGive`. The one exception is a program that ends while one of its threads is inside a file call: that thread holds the program's runs, and they return to the pool when it ends.

| Code | Name | Meaning |
| --- | --- | --- |
| -11 | `KERR_BAD_RUN` | The exit code of a task that gave back a run it did not take |

`KERR_BAD_RUN` is never a call's result, only an exit code. The other [errors](kernel-v1.md#errors) are as in v1.

## Disk

`I32 DiskRead(U32 sector, U8 *buf)` copies sector `sector` of the mounted disk, 512 bytes, into buf, for a checker such as `fsck`. It is the one raw view of the medium, and it is read-only: there is no `DiskWrite`, and every change goes through the [file calls](kernel-v1.md#files-and-directories).

- It returns 0, -4 (`KERR_INVALID`) for a sector at or past the disk's end, 16,384 for [FAT v2](../disk/fat-v2.md) (65,536 for FAT v3, [kernel v3](kernel-v3.md#disk)), or for a buf that is NULL or whose 512 bytes do not lie inside RAM, `00000000` to `T − 1`, and -8 (`KERR_CORRUPT`) when no disk is mounted, because the last mount failed. A failed transfer is -5 (`KERR_IO`), as for the file calls. The checks of the sector and of buf come first, so -4 wins over -8. buf needs no alignment.
- It holds the file system lock that serialises the file calls, so it never runs during one, and it sees the medium as the last file call left it: the kernel writes each change, the allocation table included, through to the medium before the call that made it returns.
- On any error nothing is written to buf.

## Task heaps

A task spawned with heap pages gets a first run of them from the kernel, as the heap of [v1](kernel-v1.md#task-heaps) was, and the kernel gives it nothing smaller than pages. `malloc`, `free`, `calloc` and `realloc` are the [C library](elf-v1.md#the-c-library)'s, linked into each program, and run a binary buddy allocator, the runtime's `cons32_buddy_` calls of `cons32.h`, in the program's own memory. The kernel keeps no allocator state for a task. The kernel's own tasks allocate from the system heap as in v1.

- **First run.** The kernel gives the task one run of its heap pages: those of `TaskSpawnFn`, 16 for 0, or those of a [program](#programs)'s heap request. A program's arguments are not in it. The library's start-up takes the whole run as its first arena.
- **Arenas and roots.** Each run is an arena. It starts with a side table, whole pages of one byte for each 16-byte granule of the roots that follow it: the fewest pages that cover the rest of the run, so a 16-page arena has a 1-page table and a 1-page run is all table, its first request growing the heap. The rest is split into power-of-two roots, largest first, so an 816-page arena is a 48-page table, a 512-page root and then a 256-page root.
- **Blocks.** A block is a power of two from 16 bytes up to its root's size, with no header: its table entry, the byte of its first granule, holds its order and whether it is in use, and the entries of its other granules are 0. A request takes the smallest block that holds it: 16 bytes take 16, 20 bytes take 32, and a 64 KiB request a 64 KiB block, so 128 requests of 64 KiB take 8 MiB of blocks. Block addresses are offsets from the root's base. A block is split in halves down to the size a request needs, and a freed block merges with its buddy while that is free and of the same size, up to its root. A free block's first 8 bytes hold the links of its free list.
- **Growth.** When no free block fits, the heap takes a new arena from the high end of the pool with `PagesTake`. Its roots are 16 pages while the heap holds no arena but the first, then twice the size for each arena it holds, 32, 64 and 128 pages, up to 256 pages (1 MiB), and then 256 pages at a time, never fewer than the block that the request needs. The run adds a table page for each 16 pages of roots: 17, 34, 68, 136 and 272 pages.
- **Large requests.** A request over 512 KiB takes a `PagesTake` run of exactly its pages, rounded up to whole pages, with no table: 600 KiB take 150 pages. `free` gives the run back at once with `PagesGive`.
- **Returning arenas.** When the last block in use of an arena other than the first is freed, the arena goes back to the pool with `PagesGive`. The first run stays until the task ends.
- **Failure.** `malloc`, `calloc` and `realloc` return NULL when the pool has no run for the arena or large run, or when the task holds 64 runs. `calloc` also returns NULL when count × size overflows 32 bits. `realloc` keeps the contents up to the smaller size, and returns the same pointer when the block or run already holds the new size.
- **Runs.** The heap's runs but the first are the program's `PagesTake` runs. They count toward its 64 runs and return to the pool with the rest when the program ends.

- **Misuse.** A `free` or `realloc` of a pointer that is neither a live block nor a live large run, such as a second `free` of either, a pointer into the middle of a block or a forged pointer, and heap metadata that a stray write has broken, a table entry whose order does not fit its block or a free-list link that leaves the heap's arenas, make the library call `abort`, which prints `abort` and ends the calling task with exit code -1, without changing the heap. A pointer names a live block when it is a granule of one of the heap's arenas' roots whose table entry is in use, with an order that fits there and no more than the bytes its arena has in use. Other damage from using a block after `free`, or writing past one, corrupts only the program's own heap and is not detected. The heap lies in the program's own memory, so the kernel and the other tasks run on.
- **Threads.** The heap is the program's, and so are its runs ([page runs](#page-runs)): a thread that grows it takes runs that stay until the program ends. `malloc`, `free`, `realloc` and `calloc` each hold the [program lock](#program-lock) around all of their heap work, their `PagesTake` and `PagesGive` calls included, but not `calloc`'s clear or `realloc`'s copy, so the threads of one program may call them at the same time.
- **Exports.** An exported function that another program's task calls runs the exporting program's code, so its `malloc` and `free` use the exporter's heap and its page calls the exporter's runs ([page runs](#page-runs)). A block it keeps across calls stays valid after the calling task ends, and a block it frees goes back to the exporter's heap without ending the caller, whichever of the exporter's tasks allocated it. Such a call counts as one of the exporter's threads for the lock rule above. A block must be freed by the program whose heap holds it: a pointer handed to another program's `free` is misuse there. `TaskRun` publishes a program's exports before its task has run `__cc_libc_init`, so an export called in that window finds the heap without an arena or a way to grow, and its `malloc` returns NULL. A program whose exports allocate should keep callers waiting until its `main` has begun, for example with a flag that its exports check.

## Program lock

`void ProgramLock(void)` and `void ProgramUnlock(void)` are the C library's heap lock ([ADR 0016](../../docs/adr/0016-memory-layout.md#amendment-the-c-library-is-linked-into-each-program-2026-11-27)). They are kernel calls rather than code in the library, which every program links statically, so that a later kernel can change how they lock without any program being relinked.

- **Today.** They are the kernel's own lock. `ProgramLock` turns interrupts off and adds a level, and `ProgramUnlock` takes one off and turns interrupts back on when none is left. On one CPU, with preemption only by the timer, no other task runs while a task holds it, so it is a complete lock. The levels are the calling task's own: a task switch saves them with the task, as it does the kernel's lock levels. The task also counts its `ProgramLock` levels apart from any kernel lock levels it holds.
- **Nesting.** A task that holds the lock may call `ProgramLock` again, up to 16 levels. Interrupts come back on only at the outermost `ProgramUnlock`: lock, lock and unlock leave them off, and the second unlock turns them on.
- **Kernel calls.** A kernel call that does not block, made while holding the lock, works as it does inside the kernel's lock. A program must not make a call that blocks or sleeps while it holds the lock, such as `TaskWait`, `TaskSleep`, `TaskYield`, `GetEvent` or a file call. What such a call does to the lock is unspecified: today it lets other tasks run until it returns, and a later mutex stays held across it, so the program's other threads would wait. The C library makes none while it holds it.
- **Time.** While a task holds the lock the timer interrupt waits, so no other task runs and `TimeMs` does not advance. A tick that falls due meanwhile is taken at the outermost unlock, and further ticks in that time are lost. A program should hold it only for short work. The C library holds it only while it changes the heap: `calloc` clears its block and `realloc` copies the old contents with the lock given back, since the block is the caller's alone, so neither holds it for time in proportion to the size. `realloc` takes the lock once to find the old block's size and take the new block, and again to free the old block after the copy.
- **Ending.** A task that ends while it holds the lock gives it up as it ends, as a heap call does when misuse makes it call `abort`.
- **Misuse.** A `ProgramUnlock` by a task that holds no `ProgramLock` level, even one that holds kernel lock levels, and a 17th nested `ProgramLock`, end the task with exit code -4 (`KERR_INVALID`), and the call does not return. The kernel never panics for either.
- **Later.** A later kernel may make the calls a mutex for each program, with the same names and meaning: one thread of a program holds it at a time, it nests, and it is held by a task. The program is the one whose code makes the call, as for [page runs](#page-runs), so an export's heap calls take the exporter's lock, not the lock of the calling task's program. No correct program, one that keeps the rules above, changes for that, and the move is a future ADR.

## Programs

[Programs](kernel-v1.md#programs) run as in v1, with these changes to the loader's steps:

**Step 1.** Read the whole file into a temporary run of the pool's pages: the lowest run that holds its size rounded up to whole pages, at least one.

**Step 3.** Take the code block for `.text`, `.data` and `.bss`, in that order, as the lowest run of pages that holds their size rounded up to whole pages, at least one. So at most 4 KiB is lost per program. The file's run lies below it while the program links.

The file's run returns to the pool when `TaskRunWith` returns, and so does the code block of a run that fails. If the calling task ends during `TaskRunWith`, killed or trapped, the file's run and the block it holds are freed as it ends.

**Arguments.** `TaskRunWith`'s path and argument string become argv as in [v1](kernel-v1.md#programs), but in a run of the task's own rather than in its heap: argc + 1 words of argv, then the path and each word of the arguments with their NULs, in the fewest pages that hold them, from the high end of the pool after the heap's first run. The run is the task's, counts toward its 64 [runs](#page-runs) and returns to the pool when the task ends. It is not part of the first run that [TaskMem](#memory-queries) reports, so the C library may take that run whole, and arguments of any length that the pool holds reach the program. Every program therefore takes at least one page more than its heap, even for an argv of one word.

**Packed arguments.** `TaskRunArgs(path, args, length, priority, input, output)` uses the default
heap and preserves argument boundaries by taking `length` bytes containing consecutive
NUL-terminated strings. Each terminator ends one argument, including an empty argument. Zero
length supplies no arguments after `argv[0]`. It returns `KERR_INVALID` for an out-of-RAM buffer
or a nonempty buffer without a final NUL. With zero endpoints the task runs immediately on the
usual console. A nonzero endpoint prepares a task with the [text pipeline](kernel-v5.md#text-pipelines)
rules and waits for the caller to invoke `PipeStart` before it can run.

**Heap requests** are as in v1, against the v2 pool, except that the heap a run gives is the [task heap](#task-heaps)'s first run, a size to start from and not a limit. On the system disk `/BIN/CC` and `/BIN/LD` each ask for 64 pages and `/BIN/MAKE` for 32, and each grows from there. Compiling any of CC's own sources takes CC's heap to at most 528 pages from a 16-page start, and linking CC takes LD's to 768, so the two fit the pool of the reference board at the same time.

When the task ends, its code block returns to the pool as in v1. In the table of errors, -3 is: no run in the pool for the file, for the code block or for a heap of heap_pages pages or of the program's heap request, so any heap above the pool's size, or no room in the symbol table for the exports or in the pool for the argument run. A run that fails leaves no page of the pool taken.

## Memory queries

These are the calls of [v1](kernel-v1.md#memory-queries), with the v1 code area folded into the pool.

- **`MemInfo(out)`** fills a 24-byte `KMemInfo`, six words in this order: the [page pool](#page-pool)'s size in pages and its allocated pages; the pages of its largest free run, and the pages that code blocks hold, each block counted once and a block that a `TaskRunWith` in progress holds included; and the system heap in bytes, from `__heap_start` rounded up to 8 to `__heap_end`, and the bytes of its allocated blocks, 8-byte headers included. An allocation that fails while the pool has more free pages than the largest run fails because the pool is fragmented, not full.
- **`TaskMem(id, out)`** fills a 32-byte `KTaskMem` as in v1, except that the fourth word, its program's code block size, is in pages, and the stack slots are those of the [memory map](#memory-map). `heap_base` and `heap_pages` are the base and pages of the [first run](#task-heaps) of the task's [owner](#page-runs), the run the C library takes as its first arena: for a program task the same as its task table's `heap_pages`, and for a thread of a program the program's. The heap's further arenas and large runs are `PagesTake` runs, and neither they nor the [argument run](#programs) count.

| `KMemInfo` offset | Field |
| --- | --- |
| 0 | `pool_pages_total` |
| 4 | `pool_pages_used` |
| 8 | `pool_largest_free_run`, in pages |
| 12 | `code_pages_used` |
| 16 | `heap_bytes_total` |
| 20 | `heap_bytes_used` |

| `KTaskMem` offset | Field |
| --- | --- |
| 0, 4 | `heap_base`, `heap_pages` |
| 8, 12 | `code_base`, `code_pages` |
| 16, 20 | `data_limit`, `data_base` |
| 24, 28 | `return_limit`, `return_base` |

## Shell

The [shell](kernel-v1.md#shell) is as in v1, except that `peek` and `poke` accept only aligned words inside RAM, `00000000` to `T − 1`, where `T` is the size `RAM_SIZE` reports. An address outside prints `error: address <addr> is outside RAM (00000000 to <T − 1>)`, both in eight hex digits.

## Exports

The exports are kernel calls only (*ruling*: the runtime exports were never part of the versioned core API). v1's Strings, Memory and Program-end groups and `abs` leave the table: `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strchr`, `malloc`, `free`, `realloc`, `calloc`, `exit`, `abort` and `abs` are the [C library](elf-v1.md#the-c-library)'s, which ld links into each program. The console group stays, because the console and its lock belong to the kernel, and so does every core call, in v1's order. The table is, in this order:

| Group | Exports |
| --- | --- |
| Console | `Print`, `cons32_print`, `cons32_vprint`, `cons32_putc`, `cons32_puts`, `cons32_set_attr` |
| Core | v1's core calls in v1's order, `TaskSpawnFn` to `EventAvail` |
| Page runs | `PagesTake`, `PagesGive` |
| Disk | `DiskRead` ([disk](#disk)) |
| Kernel v3 | `PagesTakeCode`, `PairArenaConfigure`, `TrapGuard`, `TrapTake` ([kernel v3](kernel-v3.md)) |
| Program lock | `ProgramLock`, `ProgramUnlock` ([program lock](#program-lock)) |

So `Print`'s shim is at `00002000`. The kernel exports no `__cc_libc_init`: every program object's [entry](elf-v1.md#entry) calls it, and the C library defines it. A program linked with `--nostdlib` that does not define it, or calls a library name it does not define, imports a name nobody exports, and `TaskRun` refuses it with -10 and names the symbol, as for any unresolved symbol ([programs](kernel-v1.md#programs)). When `__cc_libc_init` is among its imports, the console says instead that the program is not linked with the C library ([the C library](elf-v1.md#the-c-library)), the likely mistake of running a `cons32cc` object without LD.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
