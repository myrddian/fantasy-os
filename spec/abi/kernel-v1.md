# CONS-32 kernel interface v1

This is the interface of the CONS-32 kernel described in [ADR 0011](../../docs/adr/0011-phase5c-kernel.md). It pins the memory map, the records that the kernel keeps in RAM for debuggers, the symbol table and its shims, the error codes, and the names and signatures of the core kernel calls. A later kernel keeps every name in the [core API](#core-api) with the meaning given here. Every other export is available but unversioned.

The kernel is C, compiled by `cons32cc` into a [C32N v3 image](../isa/native-v3.md#native-image) that the host loads. Programs reach it only through [shims](#shims). All multi-byte fields are little-endian 32-bit words unless a field says otherwise.

Signatures use the HolyC32 type names of [HolyC32 v1](../lang/holyc32-v1.md#types). In C, `U0` is `void`, `I32` is `int32_t`, `U32` is `uint32_t` and `Bool` is `bool`. Strings (names, paths and messages) are `U8 *` in HolyC32 and `const char *` in C. Byte buffers are `U8 *` in HolyC32 and `uint8_t *` in C. The C declarations are in `kernel/include/kernel.h`, which C and HolyC32 programs can both include.

## Memory map

| Range | Use |
| --- | --- |
| `00000000–003FFEFF` | Kernel image, data, BSS, then the system heap |
| `003FFF00–003FFFFF` | [Kernel info block](#info-block) |
| `00400000–007FFFFF` | Code area: the kernel shim block, then loaded programs |
| `00800000–00BFFFFF` | [Page pool](#page-pool), 1,024 pages of 4 KiB, for task heaps |
| `00C00000–00DFFFFF` | Pair heap, reserved for Phase 5e |
| `00E00000–00EFFFFF` | Data stack slots: task slot i at `00E00000 + i·4000h`, 16 KiB each |
| `00F00000–00FFFFFF` | Return stack slots: task slot i at `00F00000 + i·4000h`, 16 KiB each |

- **System heap.** It runs from the end of the kernel's BSS (`__heap_start`) up to `003FFF00`, and the runtime's allocator manages it. It holds data that is shared on purpose and the kernel's own allocations. A kernel image that leaves less than 64 KiB of system heap panics at boot.
- **Code area.** The shim block takes the first 8 KiB, `00400000–00401FFF`: one 8-byte shim for each of the 1,024 [symbol table](#symbol-table) entries. Loaded programs go from `00402000` up to `007FFFFF`.
- **Stack slots.** Each task has one fixed data-stack slot and one fixed return-stack slot, both with the task's slot number. There are 64 slots of each, one per possible task, and slot 0 belongs to the kernel's idle task (id 0). A slot's limit is its lowest address and its base is the address 16 KiB above it.

## Boot

The code at address 0 calls `_start`, as for every C program ([startup](c-calling-v1.md#startup)), and the kernel's `_start` never returns. It runs these steps in order:

1. Clear BSS, from `__bss_start` to `__bss_end`. This runs on the native default stacks, whose tops are stack slot 63.
2. Move onto stack slot 0, the idle task's, with a load-only `__builtin_switch_context(0, context)` ([context switch](../lang/c-builtins-v1.md#context-switch)). The context is a fresh one: DS_LIMIT `00E00000`, DS_BASE and DSP `00E04000`, RS_LIMIT `00F00000`, RS_BASE and FP `00F04000`, RSP `00F03FFC` holding the address of the boot continuation, and IE 0. The switch ends in `RET`, so the continuation runs with interrupts off, and it never returns. The default stacks are abandoned, so no task's slot overlaps a live kernel stack. Every later step runs on slot 0.
3. Give the allocator the system heap, from `__heap_start` to `003FFF00`.
4. Select text mode and clear the console.
5. Check the system heap's size, empty the page pool, export the kernel's functions in [export table](#exports) order, write the [info block](#info-block) (the magic last), and print `CONS-32 kernel 1` on the first line of the console.
6. Call `KernelMain()`. The real kernel's `KernelMain` idles. TODO(kernel-v1): it starts the shell.

The kernel replaces the runtime's `start.c` (it is built with [`-nostart`](../lang/c-builtins-v1.md#target-options)), so it also defines `abort`, `exit` and `abs`.

### Panic

`U0 Panic(U8 *message)` disables interrupts, prints `PANIC: ` and the message and a newline on the console, and halts with TOS `50414E43` ("PANC" as a big-endian word). The kernel panics on a fault in its own state, such as a page range outside the pool, and when `KernelMain` returns. `Panic` is not exported.

## Info block

The info block is 256 bytes at `003FFF00`. It is the one fixed address a debugger needs: everything else is found through it. The kernel writes it at boot, the magic last, so a reader that sees the magic sees a whole block. Offsets 40–255 are 0.

| Offset | Field |
| --- | --- |
| 0 | Magic, the bytes `43 33 32 4B` ("C32K"), word `4B323343` |
| 4 | Version, 1 |
| 8 | [Crash record](#crash-record) address |
| 12 | [Task table](#task-table) address |
| 16 | Task table capacity, 64 |
| 20 | [Symbol table](#symbol-table) address |
| 24 | Symbol count: the entries in use, including withdrawn ones |
| 28 | Symbol table capacity, 1,024 |
| 32 | Current task id |
| 36 | Tick count |

The kernel updates the symbol count when an export adds an entry. TODO(kernel-v1): the current task id and the tick count are kept live once the kernel has tasks and the timer. Until then both are 0.

## Crash record

The crash record is 128 bytes in kernel memory, at the address in the info block. It describes the last trap the kernel delivered.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 4 | Sequence: bumped on every crash, 0 = no crash yet |
| 4 | 4 | Task id |
| 8 | 16 | Task name, NUL-padded |
| 24 | 48 | Words 4–48 of the [trap frame](../isa/native-v3.md#trap-frame), REASON to FAULT_ADDRESS, 12 words |
| 72 | 4 | Backtrace count, 0 to 13 |
| 76 | 52 | Up to 13 return addresses, innermost first |

TODO(kernel-v1): the trap handler, the order in which it writes the record and the backtrace walk.

## Task table

The task table holds 64 entries of 64 bytes, at the address in the info block. Entry i describes the task with id i.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 4 | Id |
| 4 | 4 | State: 0 free, 1 ready, 2 running, 3 blocked, 4 sleeping |
| 8 | 4 | Priority: 0 system, 1 interactive, 2 background |
| 12 | 16 | Name, NUL-padded |
| 28 | 4 | Heap pages |
| 32 | 4 | Entry address |
| 36 | 4 | Exit code |
| 40 | 4 | Parent id |
| 44 | 20 | Reserved, 0 |

TODO(kernel-v1): the table is all zero until the kernel has tasks. The task calls keep it live.

## Symbol table

The symbol table holds up to 1,024 entries of 32 bytes, at the address in the info block. Entries are used in order from 0 and are never freed, so the symbol count only grows.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 24 | Name, NUL-padded: 1 to 23 bytes and a NUL |
| 24 | 4 | Shim address |
| 28 | 4 | Target address. 0 means the symbol was withdrawn |

### Shims

Entry i owns the shim at `00400000 + 8·i`, which is two words: `0000000E` (`JMP`) and the entry's target. Every kernel function a program may call is reached through its shim, and so is every function a loaded program exports. Moving a function, or redefining a symbol, only rewrites the second word of its shim, so every caller follows. A withdrawn symbol's shim jumps to `WithdrawnSymbol`. TODO(kernel-v1): `WithdrawnSymbol` panics until tasks exist, and then kills its caller with exit code -10.

### Symbol calls

- `I32 SymExport(U8 *name, U32 target)` gives name a shim that jumps to target and returns 0. It returns -4 for a NULL or empty name, a name longer than 23 bytes or a target of 0, -2 when name is exported, and -3 when the table is full. Exporting a withdrawn name reuses its entry and shim. A new name takes the next entry and updates the info block's symbol count. A rejected export changes nothing.
- `U0 SymWithdraw(U8 *name)` sets name's target to 0 and points its shim at `WithdrawnSymbol`. A name that is not exported is left alone.
- `U32 SymLookup(U8 *name)` returns the shim address of an exported name, or 0 for a withdrawn or unknown name.
- `U8 *SymName(U32 address, U32 *offset)` returns the name of the symbol that address belongs to and stores address minus the symbol's address at offset, unless offset is NULL. An address in the used part of the shim block belongs to that shim's entry, withdrawn or not, and the offset is from the shim. Any other address belongs to the exported symbol with the highest target at or below it, and the offset is from that target. It returns NULL, storing nothing, when no symbol fits. The name is the table entry's own storage.

## Page pool

The page pool is 1,024 pages of 4 KiB from `00800000`. A page is free or allocated. The pool starts empty at boot.

- `U32 PagesAlloc(U32 n)` takes the lowest run of n free pages and returns the address of its first page. It returns 0, taking nothing, when n is 0, when n is above 1,024 or when no run of n free pages exists.
- `U0 PagesFree(U32 base, U32 n)` returns the n pages from base to the pool. base must be a page address in the pool and the n pages must lie inside it, or the kernel panics. Only the kernel frees pages.

TODO(kernel-v1): task heaps are made of pool pages and return to the pool when their task ends.

## Errors

A kernel call that fails returns a negative error code, `KErr`:

| Code | Name | Meaning |
| --- | --- | --- |
| -1 | `KERR_NOT_FOUND` | Not found |
| -2 | `KERR_EXISTS` | Already exists |
| -3 | `KERR_NO_SPACE` | No space |
| -4 | `KERR_INVALID` | Invalid argument |
| -5 | `KERR_IO` | I/O error |
| -6 | `KERR_BUSY` | Busy |
| -7 | `KERR_TOO_MANY` | Too many |
| -8 | `KERR_CORRUPT` | Corrupt data |
| -9 | `KERR_NOT_PROGRAM` | Not a program |
| -10 | `KERR_UNRESOLVED` | Unresolved symbol |

## Exports

At boot the kernel exports each entry of its export table, in order, so the first export's shim is at `00400000`. The table holds the core API below as each call is implemented, and these runtime functions:

| Group | Exports |
| --- | --- |
| Strings | `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strchr` |
| Console | `Print`, `cons32_print`, `cons32_vprint`, `cons32_putc`, `cons32_puts`, `cons32_set_attr` |
| Memory | `malloc`, `free`, `realloc`, `calloc` |
| Program end | `exit`, `abort` |
| Other | `abs` |

Until the kernel has tasks, `malloc`, `free`, `realloc` and `calloc` use the system heap, and `exit` and `abort` panic. TODO(kernel-v1): they then use the calling task's heap, `exit` is `TaskExit` and `abort` kills the caller with exit code -1. The kernel changes them by re-pointing their shims.

## Core API

These are the versioned kernel calls. Each one is exported when it is implemented, and the sections marked TODO are filled in then.

In the C declarations, every `name` and `path` parameter below is `const char *`, every `buf` is `uint8_t *`, and `DirCurrent` and `SymName` return `const char *`. For example, `I32 FileRead(U8 *path, U8 *buf, U32 max)` is `int32_t FileRead(const char *path, uint8_t *buf, uint32_t max)` in C.

### Tasks and time

TODO(kernel-v1): semantics, the scheduler and preemption.

| Signature | Result |
| --- | --- |
| `I32 TaskSpawnFn(U0 (*fn)(), U8 *name, I32 priority, U32 heap_pages)` | The new task's id, or -3 or -7. A heap_pages of 0 means 16 pages |
| `U0 TaskExit(I32 code)` | Does not return |
| `I32 TaskKill(I32 id)` | 0 or a negative code |
| `U0 TaskYield()` | |
| `U0 TaskSleep(U32 ms)` | |
| `I32 TaskWait(I32 id)` | The task's exit code, after blocking until it ends |
| `I32 TaskId()` | The calling task's id |
| `U32 TimeMs()` | Ticks × 10 |
| `I32 TaskInfo(I32 id, KTaskInfo *out)` | Copies one task table entry; 0 or a negative code |
| `I32 TaskForeground(I32 id)` | Routes console input to the task; 0 or a negative code |

### Files and directories

TODO(kernel-v1): semantics, following [FAT-simple v1](../disk/fat-v1.md).

| Signature | Result |
| --- | --- |
| `I32 FileRead(U8 *path, U8 *buf, U32 max)` | The file's size, or a negative code |
| `I32 FileWrite(U8 *path, U8 *buf, U32 size)` | 0 or a negative code |
| `I32 FileAppend(U8 *path, U8 *buf, U32 size)` | 0 or a negative code |
| `I32 FileDelete(U8 *path)` | 0 or a negative code |
| `I32 FileSize(U8 *path)` | The size, or a negative code |
| `I32 DirMake(U8 *path)` | 0 or a negative code |
| `I32 DirList(U8 *path, U8 *buf, U32 max)` | The number of entries, written as `NAME.EXT` or `NAME/` lines |
| `I32 DirChange(U8 *path)` | 0 or a negative code |
| `U8 *DirCurrent()` | The calling task's current directory |

### Programs

TODO(kernel-v1): loading by [ELF objects v1](elf-v1.md), linking against the symbol table and exit.

| Signature | Result |
| --- | --- |
| `I32 TaskRun(U8 *path, I32 priority)` | The task's id, or -1, -3, -4, -7, -8, -9 or -10 |

### Console input

TODO(kernel-v1): routing of input to the foreground task.

| Signature | Result |
| --- | --- |
| `I32 GetChar()` | The next character for the calling task |
| `Bool KeyAvail()` | Whether a character is waiting |

### Symbols

`U32 SymLookup(U8 *name)` and `U8 *SymName(U32 address, U32 *offset)`, as defined in [symbol calls](#symbol-calls). TODO(kernel-v1): they are exported with the shell.
