<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 kernel interface v1

Kernel interface [v2](kernel-v2.md) supersedes this one with the memory layout of [ADR 0016](../../docs/adr/0016-memory-layout.md).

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
- **Code area.** The shim block takes the first 8 KiB, `00400000–00401FFF`: one 8-byte shim for each of the 1,024 [symbol table](#symbol-table) entries. Loaded [programs](#programs) go from `00402000` up to `007FFFFF`, one block each, taken first fit: the lowest gap that holds the program's size rounded up to 8 bytes.
- **Stack slots.** Each task has one fixed data-stack slot and one fixed return-stack slot, both with the task's slot number. There are 64 slots of each, one per possible task, and slot 0 belongs to the kernel's idle task (id 0). A slot's limit is its lowest address and its base is the address 16 KiB above it.

## Boot

The code at address 0 calls `_start`, as for every C program ([startup](c-calling-v1.md#startup)), and the kernel's `_start` never returns. It runs these steps in order:

1. Write 0 over the [info block](#info-block)'s magic, so a block left in RAM by an earlier run is not taken for this kernel's before step 5 writes it. Clear BSS, from `__bss_start` to `__bss_end`. This runs on the native default stacks, whose tops are stack slot 63.
2. Move onto stack slot 0, the idle task's, with a load-only `__builtin_switch_context(0, context)` ([context switch](../lang/c-builtins-v1.md#context-switch)). The context is a fresh one: DS_LIMIT `00E00000`, DS_BASE and DSP `00E04000`, RS_LIMIT `00F00000`, RS_BASE and FP `00F04000`, RSP `00F03FFC` holding the address of the boot continuation, and IE 0. The switch ends in `RET`, so the continuation runs with interrupts off, and it never returns. The default stacks are abandoned, so no task's slot overlaps a live kernel stack. Every later step runs on slot 0.
3. Give the allocator the system heap, from `__heap_start` to `003FFF00`.
4. Select text mode and clear the console. Then load palette entries 0–15 with the standard 16-colour text palette, `000000 0000AA 00AA00 00AAAA AA0000 AA00AA AA5500 AAAAAA 555555 5555FF 55FF55 55FFFF FF5555 FF55FF FFFF55 FFFFFF` in order, so attribute `07` shows light gray on black. The boot palette is RGB332, where index 7 is nearly pure blue. Entries 16–255 keep their values. Later kernel versions repeat this step unchanged.
5. Check the system heap's size, empty the page pool, make the boot code task 0, the idle task, export the kernel's functions in [export table](#exports) order, write the [info block](#info-block) (the magic last), install the [trap handler](#traps) and print `CONS-32 kernel 1` on the first line of the console. Then mount the disk ([files and directories](#files-and-directories)). A mount that fails prints `disk: not mounted, error <code>` with the code in decimal and is not fatal.
6. Enable interrupt source 2, input FIFO not empty ([console input](#console-input)). Start timer 0 with a period of 160,000 edges, enable interrupt source 0 and enable interrupts ([scheduling](#scheduling)).
7. Spawn `KernelMain()` as task 1, named `kernel`, at system priority with no heap pages of its own, so it allocates from the system heap. It runs at once, and if it returns the task ends with exit code 0. The real kernel's `KernelMain` runs the [session](#session).
8. Loop on `TaskYield()` as the idle task. The [interrupt-wait extension](kernel-v4.md#idle-task)
   replaces this loop in the packed kernel.

### Session

`KernelMain` first reads `/SYS/BOOT.CFG`, a text file that names the session program, and then supervises that program. The system disk's file is the one line `SESSION=/BIN/SHELL`.

- **The file.** Only its first 512 bytes are read. It is split into lines at `0A`, and each line loses any `0D` and spaces at its end. The first line that begins with `SESSION=`, in uppercase, names the session: the rest of the line is its path, used as given. Every other line is ignored. A path that is empty or longer than 255 bytes names no session.
- **`U8 *SessionPath()`** (in C, `const char *SessionPath(void)`) returns that path, or `/BIN/SHELL` when the file is missing, unreadable or names no session. It is set once, before the session first runs, and any task may call it.
- **Fallback.** When the file names no session, `KernelMain` prints one line and runs the shell: `session: no /SYS/BOOT.CFG; running /BIN/SHELL` for a missing file, `session: cannot read /SYS/BOOT.CFG, error <code>; running /BIN/SHELL` for any other error of `FileRead` (-8 when no disk is mounted), and `session: /SYS/BOOT.CFG names no session; running /BIN/SHELL`. A session that is not exactly `/BIN/SHELL` is supervised as below, and when supervision stops, one line says why and the shell runs, supervised in turn: `session: no <path>; running /BIN/SHELL` when `TaskRun` returns -1, `session: <path> did not start, error <code>; running /BIN/SHELL` for any other error, and `session: <path> quit within a second 5 times; running /BIN/SHELL` after 5 quick ends.
- **Supervision.** The program runs with `TaskRun` at interactive priority, so its task is named for its file, for example `SHELL`, and becomes the [home task](#console-input) of console input. `KernelMain` waits for it to end and runs it again:
  - A program that ended less than 1,000 ms (`TimeMs`) after `TaskRun` returned is run again only after `TaskSleep(1000)`. After 5 such quick ends in a row, supervision stops. A program that lived longer resets the count and is run again at once.
  - When `TaskRun` returns -7 (no task slot) or -3 (no space), `KernelMain` calls `TaskSleep(1000)` and tries again, and these tries print nothing and do not count as quick ends. The shell is tried for as long as it takes. A session other than the shell is tried 5 times in a row, and then supervision stops with that error.
  - Any other error of `TaskRun` stops supervision.
- **The shell.** When supervision of `/BIN/SHELL` stops, `KernelMain` prints `error: no /BIN/SHELL` for -1, `error: /BIN/SHELL ended 5 times in a row within a second; not restarting it` after 5 quick ends, or `error: /BIN/SHELL did not start, error <code>`. Then it returns, so the machine idles.

The kernel replaces the runtime's `start.c` (it is built with [`-nostart`](../lang/c-builtins-v1.md#target-options)), so it also defines `abort`, `exit` and `abs` for its own code, where a call of `abort` or `exit` panics. Programs reach the exported `abort` and `exit` instead ([exports](#exports)).

### Panic

`U0 Panic(U8 *message)` disables interrupts, prints `PANIC: ` and the message and a newline on the console, and halts with TOS `50414E43` ("PANC" as a big-endian word). The kernel panics on a fault in its own state, such as a page range outside the pool, a second free of the same pages, a trap in the idle task or a reentry of the scheduler. `Panic` is not exported.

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

The kernel updates the symbol count when an export adds an entry, the current task id on every task switch and the tick count on every timer tick.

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

The [trap handler](#traps) writes every field but the sequence first and bumps the sequence last, so a reader that sees the sequence change sees a whole record. Backtrace entries past the count are 0.

The backtrace comes from the task's return stack, scanned from the trapped RSP up (`kernel/backtrace.c`), because a compiled function whose locals all live on the data stack has no frame ([ADR 0034](../../docs/adr/0034-stack-resident-locals.md)) and the FP chain skips its caller. A frame that FP names gives its return address directly and the scan follows the saved FP. Any other word is taken when it points just after a `CALL` or `CALLI` in the kernel image or a program's code block. A frame's locals can in principle hold such a word, so a scanned entry is very likely, not certainly, a return address.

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

The table is kept live: the kernel makes every change of a task's state, priority or exit code in its entry. At boot every entry is free with its own id and exit code -1, except entry 0, the idle task, named `idle` at background priority. A task's entry is filled when it is spawned: its name truncated to 15 bytes, its heap pages (0 for a task on the system heap), its entry address (the function `TaskSpawnFn` was given), exit code 0 and the id of the task that spawned it. When the task ends, the entry becomes free, its heap pages 0 and its exit code the task's, and it keeps its name and entry address until the id is used again, so a debugger can still place a crashed program's code. A running task is in state 2, a task in a ready queue in state 1, a task in `TaskWait` or `GetChar` in state 3 and a task in `TaskSleep` in state 4.

## Symbol table

The symbol table holds up to 1,024 entries of 32 bytes, at the address in the info block. Entries are used in order from 0 and are never freed, so the symbol count only grows.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 24 | Name, NUL-padded: 1 to 23 bytes and a NUL |
| 24 | 4 | Shim address |
| 28 | 4 | Target address. 0 means the symbol was withdrawn |

### Shims

Entry i owns the shim at `00400000 + 8·i`, which is two words: `0000000E` (`JMP`) and the entry's target. Every kernel function a program may call is reached through its shim, and so is every function a loaded program exports. Moving a function, or redefining a symbol, only rewrites the second word of its shim, so every caller follows. A withdrawn symbol's shim jumps to `WithdrawnSymbol`, which ends the calling task with exit code -10, as `TaskExit(-10)` does. A call from the idle task panics.

### Symbol calls

- `I32 SymExport(U8 *name, U32 target)` gives name a shim that jumps to target and returns 0. It returns -4 for a NULL or empty name, a name longer than 23 bytes or a target of 0, -2 when name is exported, and -3 when the table is full. Exporting a withdrawn name reuses its entry and shim. A new name takes the next entry and updates the info block's symbol count. A rejected export changes nothing.
- `U0 SymWithdraw(U8 *name)` sets name's target to 0 and points its shim at `WithdrawnSymbol`. A name that is not exported is left alone.
- `U32 SymLookup(U8 *name)` returns the shim address of an exported name, or 0 for a withdrawn or unknown name.
- `U8 *SymName(U32 address, U32 *offset)` returns the name of the symbol that address belongs to and stores address minus the symbol's address at offset, unless offset is NULL. An address in the used part of the shim block belongs to that shim's entry, withdrawn or not, and the offset is from the shim. An address in the kernel image, below `__bss_start`, belongs to the exported symbol with the highest target at or below it, and the offset is from that target: a symbol extends to the next exported target or to the image end. Any other address belongs to no symbol. It returns NULL, storing nothing, when no symbol fits. The name is the table entry's own storage.

## Page pool

The page pool is 1,024 pages of 4 KiB from `00800000`. A page is free or allocated. The pool starts empty at boot.

- `U32 PagesAlloc(U32 n)` takes the lowest run of n free pages and returns the address of its first page. It returns 0, taking nothing, when n is 0, when n is above 1,024 or when no run of n free pages exists.
- `U0 PagesFree(U32 base, U32 n)` returns the n pages from base to the pool. base must be a page address in the pool, the n pages must lie inside it and every one of them must be allocated, or the kernel panics with `PagesFree: range outside the page pool` or `PagesFree: page not allocated`. So a second free of the same pages panics. Only the kernel frees pages.

### Task heaps

A task spawned by `TaskSpawnFn` owns one run of heap pages from the pool, which the runtime's allocator manages as a heap of its own (`cons32_heap_create` and the other `cons32_heap_` calls of `cons32.h`). The exported `malloc`, `free`, `realloc` and `calloc` work on the calling task's heap. When the task ends, however it ends, its pages return to the pool, and so does everything it allocated. The kernel's own tasks, idle and `kernel`, have no pages and allocate from the system heap, and the exports lock the system heap while they use it.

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

After them come the core calls in this order: `TaskSpawnFn`, `TaskExit`, `TaskKill`, `TaskYield`, `TaskSleep`, `TaskWait`, `TaskId`, `TimeMs`, `FileRead`, `FileWrite`, `FileAppend`, `FileDelete`, `FileSize`, `DirMake`, `DirList`, `DirChange`, `DirCurrent`, `TaskRun`, `TaskInfo`, `TaskForeground`, `GetChar`, `KeyAvail`, `SymLookup` and `SymName`. New shims for `FileReadAt`, `SoundAcquire`, `GraphicsAcquire`, `FileStat`, `FileRename`, `TaskRunWith`, `TaskArgv`, `GetEvent`, `ConGoto`, `ConClear`, `ConPutAt`, `ConSize`, `MemInfo`, `TaskMem`, `SessionPath` and `EventAvail` follow these, in that order.

- The console exports keep the runtime's meaning, and each one holds interrupts off for the whole call, because every task shares the console. So do the [console output](#console-output) calls. A task that traps inside one leaves no lock behind ([traps](#traps)).
- `malloc`, `free`, `realloc` and `calloc` use the calling task's heap ([task heaps](#task-heaps)).
- `exit(code)` is `TaskExit(code)`, and `abort()` ends the caller with exit code -1.

## Core API

These are the versioned kernel calls. Every one is exported.

In the C declarations, every `name`, `path`, `args`, `from` and `to` parameter below is `const char *`, every `buf` is `uint8_t *`, `DirCurrent` and `SymName` return `const char *`, and `TaskArgv` is `char **TaskArgv(int32_t *argc)`. For example, `I32 FileRead(U8 *path, U8 *buf, U32 max)` is `int32_t FileRead(const char *path, uint8_t *buf, uint32_t max)` in C.

### Tasks and time

A task runs a function on its own stacks: task i has stack slot i and task table entry i. There are at most 64 tasks, ids 0 to 63, and task 0 is the idle task, which runs only when no other task is ready. Priorities are 0 system (`TASK_SYSTEM`), 1 interactive (`TASK_INTERACTIVE`) and 2 background (`TASK_BACKGROUND`). Ids are handed out in turn: a spawn takes the first free id after the last one handed out, wrapping past 63 to 1.

| Signature | Result |
| --- | --- |
| `I32 TaskSpawnFn(U0 (*fn)(), U8 *name, I32 priority, U32 heap_pages)` | The new task's id, or -3, -4 or -7. A heap_pages of 0 means 16 pages |
| `U0 TaskExit(I32 code)` | Does not return |
| `I32 TaskKill(I32 id)` | 0, -1 or -4 |
| `U0 TaskYield()` | |
| `U0 TaskSleep(U32 ms)` | |
| `I32 TaskWait(I32 id)` | The task's exit code, after blocking until it ends, or -4 |
| `I32 TaskId()` | The calling task's id |
| `U32 TimeMs()` | Ticks × 10 |
| `I32 TaskInfo(I32 id, KTaskInfo *out)` | Copies one task table entry; 0 or a negative code |
| `I32 TaskForeground(I32 id)` | Routes console input to the task; 0 or a negative code |

- **`TaskSpawnFn`** creates a ready task that calls fn with interrupts enabled and ends with exit code 0 if fn returns. It starts in the caller's [current directory](#files-and-directories). Its heap is heap_pages pool pages, 16 (64 KiB) when heap_pages is 0. It returns -4 for a NULL fn or name or a priority outside 0–2, -7 when 64 tasks exist and -3 when the pool has no run of heap_pages free pages, in that order of checks. A failed spawn changes nothing: no entry, slot or page is taken. A new task that outranks the caller runs at once.
- **`TaskExit(code)`** ends the calling task with code. Its heap pages return to the pool, its entry becomes free and every task waiting for it wakes with code. A [program](#programs) task's exports are withdrawn, its threads end and its code-area block is freed. If it is the foreground task, the [home task](#console-input) becomes the foreground task. It does not return.
- **`TaskKill(id)`** ends task id the same way with exit code -1, and returns 0. Killing the caller does not return. It returns -4 for the idle task, id 0, and for the kernel task, id 1, which runs `KernelMain` and restarts the shell ([boot](#boot)), and -1 for an id that is out of range or free. Once the kernel task has ended, a later task that takes id 1 is an ordinary task. A task inside a [file call](#files-and-directories) ends when that call completes: `TaskKill` returns 0 at once, and the task finishes the call and then ends with -1.
- **`TaskYield()`** lets every other ready task of the caller's priority run before the caller runs again, and lets a higher-priority task run if one is ready.
- **`TaskSleep(ms)`** blocks until `TimeMs()` has advanced by at least ms, then makes the task ready. It wakes on the tick that ends the wait, so it sleeps ⌈ms / 10⌉ ticks. `TaskSleep(0)` is `TaskYield()`.
- **`TaskWait(id)`** blocks until task id ends and returns its exit code. If id is already free it returns the exit code its last task left, which stays in the entry until the id is used again, or -1 for an id never used. It returns -4 for id 0, the caller's own id or an id out of range, and when the caller is the idle task, which never blocks. In the idle task `TaskSleep` only yields.
- **`TimeMs()`** is the tick count times 10. It wraps modulo 2^32.
- **`TaskInfo(id, out)`** copies task table entry id, 64 bytes laid out as in the [task table](#task-table), into the `KTaskInfo` at out and returns 0. The entry is read with interrupts off, so the copy is consistent. It returns -4 for an id outside 0–63 or a NULL out, and -1 for a free entry, copying nothing. `kernel.h` declares `KTaskInfo` and the state numbers as `TASK_FREE` to `TASK_SLEEPING`.
- **`TaskForeground(id)`** makes task id the [foreground task](#console-input) and returns 0. It returns -4 for id 0 or an id outside 0–63, and -1 for a free id, changing nothing. Any task may call it.
- A task calls these with interrupts enabled and they return with interrupts enabled. Kernel code may call `TaskYield`, `TaskSleep` and `TaskWait` while it holds interrupts off, and they return with interrupts still off ([scheduling](#scheduling)).

### Scheduling

- **Order.** Each priority has a first-in, first-out ready queue. The highest-priority ready task runs, and within a priority tasks take turns. The idle task is in no queue: it runs when every queue is empty, and every other task outranks it. A task that stops running while still ready, because its slice ended or it yielded, goes to the back of its queue.
- **Interrupts.** One handler serves every enabled source. It reads PENDING, serves the input FIFO (source 2) if its bit is set, then the timer (source 0) if its bit is set, and finally runs a woken task that outranks the running one.
- **Ticks.** Timer 0 interrupts every 160,000 edges, 10 ms at the nominal 16 MHz. The handler acknowledges the timer's expiry bit and interrupt source 0, counts the tick, makes every sleeper whose wait has ended ready, and ends the running task's slice. A slice is one tick. A task woken by the tick that outranks the running task runs at once.
- **Interrupts off.** The scheduler runs only with interrupts disabled, so a tick never interrupts a yield, a sleep, a wait or a task switch, and the scheduler is never reentered; the kernel panics if it is. Kernel calls that touch shared state disable interrupts for their duration. They nest, and the nesting depth belongs to the running task: a switch saves it with the task's context and each task resumes with its own interrupt enable.
- **Switch.** A switch uses `__builtin_switch_context` ([context switch](../lang/c-builtins-v1.md#context-switch)). A new task starts with a fresh context on its stack slot, with IE 1.

### Traps

At boot the kernel fills the trap stack fields (offsets 52–72) of a 76-byte [trap frame](../isa/native-v3.md#trap-frame) in kernel BSS, with a 2 KiB data stack (1 KiB before compiled locals moved onto the data stack, [ADR 0034](../../docs/adr/0034-stack-resident-locals.md)) and a 4 KiB return stack also in kernel BSS, sets STATUS to 0 and installs the handler `KernelTrap` with `__builtin_settvec`. Every trap with reason 1–12 is then delivered to `KernelTrap`, on the trap stack with interrupts off, which:

1. Copies frame words 4–48 into the [crash record](#crash-record), with the trapped task's id and name.
2. Scans the trapped task's return stack from the frame's RSP up to the top of its return-stack slot ([backtrace](#crash-record)), so the callers of functions without a frame are found too. Where the frame's FP, and then each saved FP above it, names a frame, it takes that frame's return address at FP + 4 and follows the saved FP at FP. Any other word counts when it points just after a `CALL` or `CALLI` in the kernel image or a program's code block, so such an entry is very likely, not certainly, a return address. It stores at most 13 return addresses, innermost first, and gives none when RSP lies outside the slot or is misaligned.
3. Bumps the sequence.
4. Prints `TRAP task <id> <name>: reason <n> at <pc>` with the id and reason in decimal and PC as 8 lowercase hex digits, for example `TRAP task 3 divider: reason 9 at 0000bd44`.
5. Writes 0 into the frame's STATUS.
6. Ends the task with exit code -1, as `TaskKill` does.
7. Switches to the next task to run with `__builtin_switch_context(0, next)`.

A trap in the idle task writes the record and panics. A task that traps inside a kernel call that holds interrupts off, such as a console export, leaves nothing behind, because the next task resumes with its own interrupt enable and nesting depth.

A task can also trap inside the scheduler, for example when it runs out of stack at a call inside `TaskYield`, `TaskSleep`, `TaskWait` or `GetChar`. Before it ends the task, the handler resets the scheduler's switch in progress: it clears the reentry check and puts a task the scheduler had taken to run, but not yet switched to, back on its ready queue. So the next switch runs normally and no ready task is lost.

**Limitation.** The kernel does not check a task's stack headroom before a kernel call. A task that runs out of stack inside a [file call](#files-and-directories), after the call has begun to change the allocation table or the medium, ends with the change half applied. Stack-headroom checks are deferred to a later phase.

### Files and directories

The file system is [FAT-simple v2](../disk/fat-v2.md) on the block medium of [peripherals v2](../devices/mmio-v2.md#block-medium). The calls have the effects of its [operations](../disk/fat-v2.md#operations), in the order given there, change stamps included: the same calls on the same image leave the same bytes as `cons32-disk` running the matching commands. Each call checks everything that can make it fail before it changes the medium, so a call that fails changes nothing, the change counter included.

- **Mount.** At boot the kernel checks the boot block, keeps a copy of it for the change counter and reads the allocation table into memory. Every table change, and every new counter value with the rest of the boot block as mounted, is written through to the medium before the call returns. If the boot block is not FAT-simple v2, a v1 image included, the mount fails with -8, or -5 for a failed transfer, and every call below except `DirCurrent` returns that code.
- **Paths.** A path that starts with `/` is absolute. Any other path is relative to the calling task's current directory. Names follow [names and paths](../disk/fat-v2.md#names-and-paths): 1 to 40 bytes, each in 20–7E and not `/`, found without regard to the case of `a`–`z` and created as written. `.` and `..` are resolved lexically before lookup and `..` at the root stays at the root. An empty path, an empty component, a trailing `/`, a name that breaks the name rule, a path that holds more than 16 names at any point of its resolution and a resolved path whose canonical form is longer than 255 bytes are -4, and so is a NULL path.
- **Buffers.** Before it changes anything, a call that takes a buffer (`FileRead`, `FileReadAt`, `FileWrite`, `FileAppend`, `DirList` and `FileStat`, whose out is a buffer of `sizeof(KFileStat)` bytes) checks that buf is not NULL and that the range from buf to buf + size, where size is the call's size or max, lies inside RAM, `00000000–00FFFFFF`, without wrapping past `FFFFFFFF`. Otherwise it returns -4 and changes nothing. A size of 0 passes, with any buf, except that `DirList` needs a buf and `FileStat` an out. RAM is the only memory a buffer may name, and reading the device range has side effects, so the kernel checks the range rather than probing it. A copy to or from a checked buffer cannot trap.
- **Current directory.** Each task has one, kept in its control block as a canonical absolute path such as `/SYS/BIN`, at most 255 bytes, whose names have the case stored on the disk, so `DirChange("/sys/bin")` sets `/SYS/BIN` when the disk holds `SYS` and `BIN`. Boot's tasks start at `/`, and a spawned task starts in its parent's. `DirChange(path)` sets it to the directory that path names and returns 0, or -1 when it is missing, -4 when it names a file and -8 for a corrupt directory, changing nothing. `DirCurrent()` returns the calling task's, which stays valid until the task changes or ends it. A task whose current directory, or a directory above it, is renamed keeps the old path, which then names nothing or something else: the kernel does not update it.
- **Errors.** A missing name or directory on the way is -1 and a name that exists already, in any case, is -2 (`DirMake` and `FileRename`). A file call on a directory, a directory call on a file, a component on the way that names a file, the root or a final `.` or `..` where a new name is needed, deleting a directory that is not empty and moving a directory into itself are -4. No free clusters for the whole change, a full root directory and a change counter at `FFFFFFFF` are -3. A transfer that fails is -5, and anything the format calls corrupt is -8.
- **Locking.** One task at a time uses the file system: a call waits, sleeping a tick at a time, while another task's call is in progress. Each sector command holds interrupts off. Before each command the driver acknowledges any status an earlier command left. A `TaskKill` of a task inside a call takes effect when the call completes, so a kill never stops a call halfway. After the buffer check, the only user memory a call reads is its path, which it resolves before any change. A task that traps on a bad path gives up the lock as it ends, leaves the disk idle and leaves the medium unchanged.

| Call | Effect |
| --- | --- |
| `FileRead(path, buf, max)` | Copies the first min(size, max) bytes of the file into buf and returns its size, so a result above max means the copy is short. A corrupt chain is -8 |
| `FileReadAt(path, buf, max, offset)` | Copies up to max bytes from offset and returns the whole file's size. At or beyond the end it copies nothing. It uses the same validation and locking as `FileRead` |
| `FileWrite(path, buf, size)` | `write`: creates the file or replaces its data |
| `FileAppend(path, buf, size)` | `append`. A missing name is created, even with 0 bytes |
| `FileDelete(path)` | `rm`: deletes a file or an empty directory |
| `FileSize(path)` | The file's size, from its entry |
| `DirMake(path)` | `mkdir` |
| `DirList(path, buf, max)` | Writes one line for each live entry but `.` and `..`, in directory order, each the name as stored, with a `/` after a directory's, followed by `\n`, then a NUL, and returns the count. It is -3 when the lines and the NUL do not fit in max bytes |
| `FileStat(path, out)` | Copies the size, the change stamp and whether it is a directory (1) or a file (0) of the entry that path names into out, and returns 0. A directory's size is 0. The root has no entry and gives size 0, stamp 0 and a directory. It takes no stamp |
| `FileRename(from, to)` | [`rename`](../disk/fat-v2.md#rename): moves the file or directory at from to the new name to, in the same directory or another, with its checks in the spec's order. A to that exists, in any case, is -2. A directory moved into itself, such as `/A` to `/A/B`, is -4, decided on the names before to's directories are looked up. A to that names from's own entry changes only the case, in place, with a new stamp. A directory whose entries would then hold more than 16 names or 255 bytes in their paths is -4, so every entry stays reachable |

| Signature | Result |
| --- | --- |
| `I32 FileRead(U8 *path, U8 *buf, U32 max)` | The file's size, or a negative code |
| `I32 FileReadAt(U8 *path, U8 *buf, U32 max, U32 offset)` | The whole file's size, or a negative code |
| `I32 FileWrite(U8 *path, U8 *buf, U32 size)` | 0 or a negative code |
| `I32 FileAppend(U8 *path, U8 *buf, U32 size)` | 0 or a negative code |
| `I32 FileDelete(U8 *path)` | 0 or a negative code |
| `I32 FileSize(U8 *path)` | The size, or a negative code |
| `I32 DirMake(U8 *path)` | 0 or a negative code |
| `I32 DirList(U8 *path, U8 *buf, U32 max)` | The number of entries, written as `NAME` or `NAME/` lines |
| `I32 FileStat(U8 *path, KFileStat *out)` | 0 or a negative code |
| `I32 FileRename(U8 *from, U8 *to)` | 0 or a negative code |
| `I32 DirChange(U8 *path)` | 0 or a negative code |
| `U8 *DirCurrent()` | The calling task's current directory |

`KFileStat` is `{ uint32_t size, stamp; uint8_t is_dir; }`, in that order, as `kernel.h` declares it: size at byte 0, stamp at 4 and is_dir at 8, 12 bytes with padding, of which the kernel writes the first 9.

### Sound device ownership

`I32 SoundAcquire()` reserves the [sound device](../devices/mmio-v3.md) for the calling task.
It returns 0 for a new claim or a repeated call by the owner, -6 if another task holds the claim,
and -4 from the idle task. Acquiring a claim leaves the sound registers alone. The claim is
cooperative. It is available to any task and does not restrict guest MMIO accesses.

When the owner exits, is killed or traps, task cleanup stops all eight sample channels, writes zero
to all eight synth CONTROL registers and disables the filter output before making the claim available
to another task. This ends new sound from those sources. Queued PCM and sample RAM are preserved.

### Graphics device ownership

`I32 GraphicsAcquire()` reserves the [graphics effects](../devices/mmio-v5.md) for the calling task.
It returns 0 for a new claim or a repeated call by the owner, -6 if another task holds the claim,
and -4 from the idle task. This is cooperative and leaves guest MMIO accesses available.

On an initial claim, the kernel saves MODE, RASTER, PRESENT_CONTROL, PRESENT_ORIGIN,
PRESENT_CLIP_ORIGIN, PRESENT_CLIP_SIZE and PRESENT_KEY. When the owner exits, is killed or traps,
the kernel writes GRAPHICS_RELEASE and restores the saved working registers before releasing the
claim. The release cancels pending page flips and disables buffered raster routing and the display
Copper at vertical blank. An admitted blit completes on its original schedule.

### Programs

A program is one program object of [ELF objects v1](elf-v1.md), as `cons32cc` writes it, in a file. It is linked against the symbol table, so it reaches the kernel and every other program only through shims.

| Signature | Result |
| --- | --- |
| `I32 TaskRun(U8 *path, I32 priority)` | The task's id, or -1, -2, -3, -4, -5, -7, -8, -9 or -10 |
| `I32 TaskRunWith(U8 *path, U8 *args, I32 priority, U32 heap_pages)` | The same |
| `U8 **TaskArgv(I32 *argc)` | The caller's argv |

`TaskRunWith(path, args, priority, heap_pages)` reads the file at path and runs it as a new ready task at priority, with a heap of heap_pages pool pages, 16 (64 KiB) when heap_pages is 0, or the program's own heap request when that is larger, and with the arguments args, which may be NULL. `TaskRun(path, priority)` is `TaskRunWith(path, NULL, priority, 0)`. The task is named for the file: its name without the extension, in uppercase, truncated to 15 bytes, so `/BIN/TST/HELLO` runs as `HELLO`. Its table entry's entry address is the program's `__cc_entry`. It runs in the caller's current directory, and if it outranks the caller it runs at once. The loader:

1. Reads the whole file into the system heap.
2. Checks it against ELF objects v1: the header, the nine sections by name, type and extent, every symbol name and section, and every relocation's type, symbol and word. Each section and the section header table must start at a multiple of 4, `.text`, `.data` and `.bss` must be whole words, and the header, the section header table and the file extents of the sections other than `.bss` must not overlap.
3. Takes one code-area block for `.text`, `.data` and `.bss`, in that order, copies in `.text` and `.data` and zeroes `.bss`.
4. Gives every symbol its final address: a defined symbol its section's address plus its value, an `SHN_ABS` symbol its value, and an undefined symbol the shim address of the exported name (`SymLookup`).
5. Applies each `R_CONS32_32` of `.rel.text` and `.rel.data`: the word at `r_offset` in its section becomes S + A, A being the word in place.
6. Exports each global `STT_FUNC` symbol of `.text` other than `__cc_entry` and `main` ([symbol calls](#symbol-calls)), so its shim jumps into the program.
7. Creates the task with its heap and places its arguments there, then starts it. The task calls `__cc_entry` with interrupts on and then `TaskExit` with its result.

**Heap requests.** A program object may define a global 32-bit data word `__cc_heap_pages` ([ELF objects v1](elf-v1.md#heap-requests)). When that symbol lies wholly in `.data`, its initial value, read from the file after step 2, is the program's request in pages, and the heap is the larger of the request and the caller's heap_pages (16 for 0). A definition anywhere else, such as in `.bss`, requests nothing. The rest is unchanged: a heap above the pool's 1,024 pages, or one the pool has no run for, fails with -3 at step 7 and leaves nothing behind. So `TaskRun` runs a program with the heap it asks for, and a caller can give it more but never less. On the system disk `/BIN/CC` asks for 768 pages (3 MiB), `/BIN/LD` for 768, which leaves room over the 497 to 512 pages that linking CC takes, and `/BIN/MAKE` for 32. CC and LD together ask for 1,536 pages, more than the 1,024-page pool, so the two cannot run at the same time: the second fails with -3 while the first runs. `make` runs one command at a time, and its own 32 pages fit beside either.

**Arguments.** The kernel copies path and args into the new task's heap as one allocation: the argv table of argc + 1 words, then the path and the words of args, each with its NUL. args is split at runs of spaces (`20`), so leading, trailing and repeated spaces make no empty words. There is no quoting or escaping, and other bytes, tabs included, belong to the words. `argv[0]` is path exactly as given, `argv[1]` to `argv[argc - 1]` are the words in order and `argv[argc]` is NULL. A NULL or empty args, or one of spaces only, gives argc 1. Both strings are checked first, before anything is taken: each must start in RAM and have its NUL in RAM, found by a scan that never reads past `00FFFFFF`, so the device range is never read. The kernel measures them then and later copies only the measured bytes, so a string that the caller changes meanwhile cannot make the copy overrun. The heap holds the copy for the task's lifetime, so its own allocations have that much less room.

`TaskArgv(argc)` returns the calling task's argv and, unless argc is NULL, stores its argc there. A task that was not run with `TaskRunWith` or `TaskRun`, such as a thread from `TaskSpawnFn` or a kernel task, gets argc 0 and an argv of one NULL entry, its own, set to NULL again on every call. A program object whose `main` takes two parameters calls it from `__cc_entry` ([entry](elf-v1.md#entry)).

**Export policy.** In version 1 the export is implicit: every global function of a program's `.text` but `__cc_entry` and `main` goes into the one system symbol table, whether or not another program calls it, and a name that is exported already makes `TaskRun` fail with -2. So a program should declare every helper that it does not mean to share `static`. The shell exports nothing. Phase 5d revisits the policy, for example with opt-in exports or namespaces.

The system heap's file copy is freed when `TaskRun` returns. The kernel has already done the rest of `start.c`'s work: the console is set up and the task's heap is its own.

When the task ends, however it ends:

- Every symbol whose target lies in its block is withdrawn, so a later call through such a shim ends its caller with -10 ([shims](#shims)). The withdrawn entries and their shims stay, and exporting the same name again reuses them.
- Every other live task whose entry address lies in the block, a thread the program spawned with `TaskSpawnFn`, ends with exit code -1, as `TaskKill` ends it. A thread inside a [file call](#files-and-directories) finishes the call first and ends when it completes. Any other thread ends at once, before the program's own entry is freed. A thread that killed the program ends with it.
- Its heap pages are freed, and so is the block, but only once no task can run in it or read from it: when the program ends, or, if a thread was inside a file call, when the last such thread ends. Until then the block is not given to another program.

Withdrawal only stops new calls. A task that is executing inside another program's exported function when that program ends is not ended and keeps running in the freed block. Only threads whose entry lies in the block are tracked.

| Code | Cases |
| --- | --- |
| -4 | A NULL path, a path or non-NULL args that does not start in RAM or has no NUL before the end of RAM (`00FFFFFF`), a priority outside 0–2, or a function to export whose name is longer than 23 bytes |
| -1, -4, -5, -8 | The error of `FileSize` or `FileRead` for path ([files and directories](#files-and-directories)), such as -1 for a missing file and -4 for a directory |
| -9 | A file that is not an ELF32 `ET_REL` object for `e_machine` `C032`, or a library object, which has no global `__cc_entry` at offset 0 of `.text` |
| -8 | An object that breaks ELF objects v1 in any other way |
| -3 | No room in the system heap for the file, in the code area for the block, in the symbol table for the exports, in the pool for a run of heap_pages pages or of the program's heap request, so any heap above 1,024 pages, or in the new heap for the arguments |
| -10 | An undefined symbol that no one exports. The console shows `TaskRun: unresolved symbol <name>` |
| -2 | A function to export whose name is exported already, for example by another copy of the program that is still running. The console shows `TaskRun: symbol <name> is exported already` |
| -7 | 64 tasks exist |

The checks run in the order of the steps, and the exports, the task's creation and its start happen together with interrupts off, after every check. A run that fails changes nothing: no task, heap page, code-area block, symbol or system heap memory is left taken. If the calling task ends during `TaskRun`, the file copy and the block it holds are freed as it ends.

### Console input

Console input is the key and character events of the [input FIFO](../devices/mmio-v2.md#character-input-events). Exactly one task, the **foreground task**, receives them. `TaskForeground` chooses it, and there is none at boot.

| Signature | Result |
| --- | --- |
| `I32 GetChar()` | The next character for the calling task, after blocking until there is one |
| `Bool KeyAvail()` | Whether `GetChar` would return at once |
| `I32 GetEvent()` | The next key or character event for the calling task, after blocking until there is one |
| `Bool EventAvail()` | Whether `GetEvent` would return at once |

- **Delivery.** Interrupt source 2 is enabled at boot. Its handler pops at most 32 events from the FIFO and acknowledges the source, which stays pending while events remain. Keyboard events (type 1) and character events (type 7) are kept, and every other event is discarded.
- **Queue.** The kept events go, as the FIFO's words, to one queue of 256 events that belongs to the foreground task, in the order they arrived. An event that arrives when the queue is full, or when there is no foreground task, is dropped. The FIFO drops events itself when it is full. Nothing waits for room, so input never blocks a task or the kernel. A desktop keystroke takes 3 events (the press, the character and the release) and a shifted one 5, so the queue holds about 50 to 85 typed characters. `GetChar`, `KeyAvail`, `GetEvent` and `EventAvail` all draw from this queue, and each takes what it wants.
- **Changing the foreground** empties the queue, so events typed for one task never reach another. Making the foreground task the foreground again changes nothing.
- **`GetChar()`** drops the key events at the front of the queue and returns the code point of the character after them, if the caller is the foreground task. Otherwise, or when no character is queued, it blocks, in state 3, until the caller is the foreground task and a character has arrived. It returns -4 in the idle task, which never blocks.
- **`KeyAvail()`** is true when the caller is the foreground task and a character is queued. Like `GetChar`, it drops the key events in front of the next character, so a program that polls `KeyAvail` and reads with `GetChar` never fills its queue with key events.
- **`GetEvent()`** returns the event at the front of the queue as the FIFO word, `type << 24 | payload`, if the caller is the foreground task: `01xxxxxx` for a key, with the SDL scancode in bits 15:0 and bit 16 set for a press, and `07xxxxxx` for a character, with the code point in bits 20:0. Otherwise, or when the queue is empty, it blocks, in state 3, like `GetChar`. Every event word it returns is positive. It returns -4 in the idle task.
- **`EventAvail()`** is true when the caller is the foreground task and an event is queued. It drops nothing. GetEvent readers poll with `EventAvail`, not `KeyAvail`, which would drop their key events.
- **Keys that also send a character.** The desktop sends a press of Return (scancode 40), keypad Enter (88) and Backspace (42), and Ctrl-C, both as the key event and, right after it, as the character U+000A, U+0008 or U+0003 ([character input events](../devices/mmio-v2.md#character-input-events)). MCP's `console_type` sends only the characters. A `GetEvent` reader that handles text should act on those characters and ignore the key events of these keys, so that each press counts once on every host, and use key events for keys that send no character, such as the arrows and Escape, and for releases.
- **The home task.** `KernelMain` names each session program it starts ([session](#session)) as the home task and makes it the foreground task. When the foreground task ends, however it ends, the home task becomes the foreground task, or no task when the home task itself ended. So a program the shell runs and waits on gets the input while it runs, and the shell gets it back when the program ends.

### Console output

The console is text mode: 80 columns by 30 rows of cells, each a CP437 character byte and an attribute byte, in text RAM at `F0057000`, with the cursor register at `F0056004` ([text mode](../devices/mmio-v2.md#text-mode)). The console exports write at the cursor. These calls place text anywhere. A position is a column x from 0 to 79 and a row y from 0 to 29, from the top left. Each call holds interrupts off for its change, like the console exports, because every task shares the console.

| Signature | Result |
| --- | --- |
| `U0 ConGoto(I32 x, I32 y)` | Moves the cursor to x, y, where the next console output goes |
| `U0 ConClear()` | Blanks every cell, a space with the current attribute, and moves the cursor to 0, 0 |
| `U0 ConPutAt(I32 x, I32 y, U8 ch, U8 attr)` | Writes the byte ch with attribute attr to the cell at x, y and leaves the cursor where it is |
| `U0 ConSize(I32 *w, I32 *h)` | Stores the width, 80, at w and the height, 30, at h |

- A position off the screen changes nothing: `ConGoto` keeps the cursor and `ConPutAt` writes no cell.
- `ch` is the cell's byte as it is, not mapped from Unicode, so `ConPutAt` can draw any CP437 glyph.
- `ConSize` skips a NULL pointer, and one whose word is not in RAM (`00000000–00FFFFFF`), so it never writes to the device range.

### Memory queries

These report the system's memory, for the memory map viewer. Each is copied with interrupts off, so it is consistent, and then to the caller.

| Signature | Result |
| --- | --- |
| `I32 MemInfo(KMemInfo *out)` | 0, or -4 |
| `I32 TaskMem(I32 id, KTaskMem *out)` | 0, -1 or -4 |

- **`MemInfo(out)`** fills a 24-byte `KMemInfo`, six words in this order: the [page pool](#page-pool)'s pages, 1,024, and its allocated pages; the code area's program part in bytes, `00402000–007FFFFF`, and the bytes of its blocks, each rounded up to 8 as it is taken, including a block that a `TaskRun` in progress holds; and the system heap in bytes, from `__heap_start` rounded up to 8 to `003FFF00`, and the bytes of its allocated blocks, 8-byte headers included.
- **`TaskMem(id, out)`** fills a 32-byte `KTaskMem` for task id, eight words in this order: its heap's first page address and its page count, both 0 for a task on the system heap; its program's code-area block address and size, both 0 for a task that is no program, such as a thread; and its data stack slot's limit and base and its return stack slot's limit and base ([memory map](#memory-map)). It returns -1 for a free entry and -4 for an id outside 0–63, copying nothing.
- Both return -4 for an out that is NULL or does not lie wholly in RAM, writing nothing. `kernel.h` declares `KMemInfo` and `KTaskMem`.

### Symbols

| Signature | Result |
| --- | --- |
| `U32 SymLookup(U8 *name)` | The shim address of an exported name, or 0 |
| `U8 *SymName(U32 address, U32 *offset)` | The name of the symbol address belongs to, or NULL |

Both are as defined in [symbol calls](#symbol-calls).

## Shell

The shell is the HolyC32 program `/BIN/SHELL`, built with `cons32cc` from `system/shell/shell.HC`, which includes the other `system/shell/*.HC` files and the error texts it shares with the tools, `system/include/error_text.HC` ([ADR 0011](../../docs/adr/0011-phase5c-kernel.md)). It is one translation unit and every function in it is `static`, so it exports nothing ([export policy](#programs)) and a program may use any name. It is the system disk's [session](#session), so the kernel runs it at boot and runs it again whenever it ends. It uses only exported kernel calls.

- **Prompt.** At start it prints `CONS-32 shell. Type help for the commands.`, then for each command the prompt `<cwd>> `, for example `/> `.
- **Input.** The shell reads console events with `GetEvent`. Printable ASCII (U+0020–U+007E) inserts at the cursor. The line wraps at the console width and accepts up to 512 characters. Left and Right move one character, Home and End jump to the ends, Delete removes the character at the cursor, and Backspace (U+0008 or U+007F) removes the preceding one. Enter (U+000A or U+000D) submits the whole line. The shell uses key presses for navigation and Delete, and uses character events for Backspace and Enter.
- **History.** Up and Down move through the last 32 nonblank commands of the current shell session. Consecutive identical commands take one slot. A recalled command can be edited independently. Down past the newest entry restores the draft and its cursor position.
- **Commands.** Unquoted spaces delimit arguments. Single or double quotes keep their contents in one argument, and adjacent quoted and unquoted fragments form one word. Empty quotes pass an empty argument. Outside quotes, a backslash quotes a space, bar, ampersand, greater-than sign, quote, or backslash. Inside double quotes it quotes a double quote or backslash. Inside single quotes it is literal. An unclosed quote rejects the whole line before launching anything. The first word names the command, case-insensitively. Addresses and values are hex, with an optional `0x`, and counts and task ids are decimal.

| Command | Action |
| --- | --- |
| `help [name]` | List the commands or show the help page for `name` |
| `ls [path]` | List a directory, the current one by default, as `DirList` writes it |
| `cd path` | Change directory |
| `cat path` | Show a file's bytes, with a newline after the last if it has none |
| `mkdir path` | Make a directory |
| `rm path` | Remove a file or empty directory |
| `run path [args] [&]` | Run a program with `TaskRunArgs` and the default heap. `argv[0]` is the selected path and the decoded words become `argv[1]` onward. The shell gives a foreground task keyboard input, waits, and prints `exit <code>`. A final standalone unquoted `&` launches at background priority and prints `task <id> started` |
| `mem` | Run `/BIN/MEM` in the foreground to show memory usage. |
| `ver` | Print the running kernel's release and the shell's own release, each as `major.minor.patch+build` |
| `ps` | The header `ID STATE    PRIORITY    NAME            PAGES`, then one line per live task in id order, printed as `%2d %-8s %-11s %-15s %u`: id, state (`ready`, `running`, `blocked` or `sleeping`), priority (`system`, `interactive` or `background`), name and heap pages |
| `kill id` | Kill a task and print `killed task <id>`. The idle task and the kernel task cannot be killed: `error: task <id> is the idle task; it cannot be killed`, or `the kernel task` for id 1 |
| `peek addr [count]` | Show count words (1 to 256, default 1) from addr, four per line, as `aaaaaaaa: wwwwwwww ...` in lowercase hex |
| `poke addr value` | Write the word value at addr |
| `sym name` | Show the shim address of an exported name as `<name> <8 hex digits>` |
| `sym addr` | Show the symbol addr belongs to as `<name>+<offset>`, the offset in decimal bytes. An address is told from a name by its leading digit |

- **Program lookup.** A command that is not a built-in launches a program directly. An explicit path is used as given and can be absolute or relative to the shell's current directory. A bare name is looked up in `/BIN`, `/DEMO`, then the current directory. `run` uses the same lookup and reports the exit code on success as well as failure. Direct foreground commands report nonzero status. Both forms accept a trailing `&` to run in the background.
- **Packaged variants.** `help`, `ls`, `cat`, `mkdir`, `rm`, and `mem` run their packaged program when given flags, extra operands, or a trailing `&`. Their shortest foreground forms use the corresponding shell built-ins.
- **Lisp programs.** A command or `run` path ending in `.LSP`, ignoring ASCII case, starts `/BIN/LISP` with the source path as its first argument, followed by the other words. A relative source path uses the shell's current directory. [Lisp program launch](../lang/lisp-v1.md#running-programs)
- **Pipelines.** An unquoted and unescaped `|` separates two to eight foreground stages, with optional spaces. Stages are loaded before they run, then execute concurrently. The first has keyboard input and the last writes to the console. An intermediate stage uses the executable for its name even when there is a shell built-in with that name. The shell waits for all stages and reports the last stage's status when nonzero. [Text streams](kernel-v5.md#text-pipelines)
- **Output files.** An unquoted and unescaped `>` or `>>` at the end of a command or pipeline sends its text output to one guest file. `>` creates or truncates the file and `>>` opens it for append or creates it. The shell opens the destination after the stages load and before they run, including commands that emit no output. Quoting works in the destination path. The destination preserves the shell's directory at launch. A standalone executable can follow the destination with a space and `&` to run in the background. Foreground commands return to the prompt after writing finishes. Shell launch errors, file write errors, and exit status appear on the console. For a program that exits successfully, a file write error produces exit status 1. [File output streams](kernel-v5.md#file-output-streams)
- **RAM only.** `peek` and `poke` read and write memory directly, since every task shares one address space, but only aligned words inside RAM, `00000000–00FFFFFF`. They check the range first, because device reads have side effects and an address past RAM is a bus error.
- **Errors** are one line, `error: <message>`, in the style of the compiler's diagnostics, and the shell goes on. A failed kernel call prints `error: cannot <verb> '<path>': <meaning>`, where the meaning of -1 to -10 is `not found`, `already exists`, `no space left`, `not valid here`, `disk error`, `busy`, `too many tasks`, `corrupt data`, `not a program` and `it needs a symbol nobody exports`. A wrong number of arguments prints `error: missing argument; usage: <usage>` or `error: too many arguments; usage: <usage>`, and an argument that does not parse prints `error: '<text>' is not <what>; usage: <usage>`. An unknown command prints `error: unknown command '<name>'; type help for the list`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
