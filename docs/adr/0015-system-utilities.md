<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0015 · System utilities and self-hosting

**Status:** Proposed. Written while the owner was away, from decisions the owner made in conversation. The items marked *ruling* were decided by the implementer and need the owner's review.

## Context

After the kernel (0011), the owner asked for the system utilities before the HolyC32 REPL. The goal is a minimal but complete self-hosted system: CONS-32 rebuilds its own tools from its own disk, using real utilities.

The owner decided these points:

- **SHELL is the lowest access point,** "the UEFI of this system". It is optional and is not the user environment. Sessions, meaning the REPLs and later a desktop, are the real shells. They use the utilities directly and do not depend on SHELL. The kernel starts a configured session and falls back to SHELL.
- **The compiler writes one object per file by default.** Today's whole-program mode moves behind `--compile-all`, which is fine on the Mac. The measurements: a whole-program self-compile peaks at about 78 MB, and one file at a time peaks at 3.0 MB or less.
- **A linker and an on-machine `make`** are part of the system.
- **`make` uses a change counter.** Every write stamps the file with the next value of a counter kept on the disk, and `make` compares stamps (option A).
- **Microcode is loaded from disk.** Microcode goes in "bands" on the disk, CADR-style. The boot ROM loads a band at power-on, then the kernel (option B). A control store used as a cache, backed by a common microcode library, is a later idea for the Lisp phase.
- **Utilities.** The list is the compiler, assembler, disassembler and symbol viewer, memory map viewer, debugger, vim-style editor, linker, the microcode tools and a pager. Added to it: file tools, hexdump, find and grep, fsck, help and `make`.
- **Disk layout.** `/BIN` holds system binaries, `/BIN/TST` the tests and `/DEMO` the demos.

## Decision

### Kernel additions (kernel interface v1, additive)

| Call | Purpose |
| --- | --- |
| `I32 TaskRunWith(U8 *path, U8 *args, I32 priority, U32 heap_pages)` | Run a program with an argument string and a heap size. 0 pages means the default of 16. The kernel copies `args` into the task's heap |
| `U8 **TaskArgv(I32 *argc)` | The calling task's arguments, split at spaces, with `argv[0]` the program path |
| `I32 GetEvent()` | The next input event word for the foreground task, both character and key events, in the input FIFO format. `GetChar` stays characters only |
| `U0 ConGoto(I32 x, I32 y)`, `U0 ConClear()`, `U0 ConPutAt(I32 x, I32 y, U8 ch, U8 attr)`, `U0 ConSize(I32 *w, I32 *h)` | Full-screen text control |
| `I32 FileStat(U8 *path, KFileStat *out)` | Size, directory flag and change stamp |
| `I32 FileRename(U8 *from, U8 *to)` | Rename or move within the disk |
| `I32 MemInfo(KMemInfo *out)`, `I32 TaskMem(I32 id, KTaskMem *out)` | Page pool, code area and system heap use, and each task's heap, code block and stack slots, for the memory map viewer |
| `U8 *SessionPath()` | The session program named by `/SYS/BOOT.CFG`. The kernel falls back to the shell when it names none, and a non-shell session that fails to start or quits at once is tried 5 times in a row before that fallback |
| `Bool EventAvail()` | Whether an input event is waiting, without taking it. `KeyAvail` drops key events, and the editor polls with `GetEvent` |

The C runtime's `__cc_entry` calls `main(argc, argv)` with `TaskArgv`. Programs that define `main(void)` keep working.

### FAT v2: longer names and change stamps (*ruling*)

Awaiting the owner: the 64-byte entry, the 40-byte name and the name-byte rule (printable ASCII, 20–7E, other than `/`, because tab and newline separate the fields and lines of `DirList` and `cons32-disk ls`) are rulings.

36 of the compiler's 73 source names do not fit 8.3. For example, `codegen_context.c` does not. Self-hosting the sources as they are therefore needs longer names. The ruling is to widen the directory entry rather than add VFAT-style name chains:

- **Entries.** A directory entry is 64 bytes:

  | Bytes | Field |
  | --- | --- |
  | 40 | Name, ASCII, NUL-padded. Compared case-insensitively and stored as written |
  | 1 | Attributes |
  | 3 | Reserved |
  | 4 | Change stamp (u32) |
  | 4 | First cluster (u32) |
  | 4 | Size (u32) |
  | 8 | Reserved |

  A sector holds 8 entries. The root directory keeps its 32 sectors, which now hold 256 entries.
- **Boot block.** The format version becomes 2. The disk-wide change counter is a new word at offset 32.
- **Stamping.** Every create, write, append, rename and mkdir takes the next counter value. The counter is written before the entry, as one more step in each operation's order of effects.
- **Old images.** v1 images are rejected with a clear message. `cons32-disk IMAGE upgrade` converts them.
- **Tools.** `cons32-disk` and the kernel both implement v2. The byte-for-byte cross-check against `cons32-disk` stays.

### The compiler and the build tools

- **`cons32cc FILE`** compiles one C or HolyC32 file into one ELF object, `FILE.o` unless `-o` says otherwise. Several input files without `--compile-all` is an error. `-c` is kept as an alias, so existing scripts still work.
- **`cons32cc --compile-all FILES…`** is the current whole-program mode. The host Makefile uses it, or per-file compiles plus `ld`, for the kernel, the self-check and the native images.
- **`ld -o OUT OBJ…`** merges objects into one program object. It resolves references between them, leaves kernel imports undefined and requires exactly one `__cc_entry`. It is written in the compiler's C subset behind the same `sys.h` layer, and builds on the host and on CONS-32 from the same source.
- **`make [TARGET]`** reads `MAKEFILE` in the current directory. It supports:
  - rules, `target: deps` followed by tab-indented commands;
  - `NAME = value` and `$(NAME)`.

  A command runs a program with `TaskRunWith` and no shell. A target is rebuilt when it is missing or any dependency has a newer stamp.
- **Host side.** `compiler/sys_cons32.c` implements `sys.h` with the kernel's file calls, so the compiler, `ld` and `make` all run on CONS-32.

### Utilities, in build order

1. **Text and file tools:**
   - `more`, a pager with space, `b`, `/` search and `q`;
   - `cp`, `mv`, `rm`, `mkdir`, `ls -l` (with stamps);
   - `hexdump`, `grep`, `fsck`;
   - `help`, which reads `/SYS/HELP/NAME.TXT`.
2. **The editor `vi`:**
   - normal, insert and command modes;
   - `hjkl`, `w`, `b`, `0`, `$`, `x`, `dd`, `yy`, `p`, `i`, `a`, `o`, `u` (one level), `/` search;
   - `:w`, `:q`, `:wq` and `:q!`.

   It uses `GetEvent` and the console calls.
3. **The compiler, linker and `make`** on the machine, then the self-hosting proof.
4. **`as`, the assembler.** It ports `cons32-native asm` to C and writes ELF objects. **`dis`** disassembles ELF and C32N files, shows sections, symbols and relocations, and resolves against the kernel's symbol table.
5. **`mmap`, the memory map viewer.** It is a full-screen live view of the page pool, the code area and every task's heap and stacks.
6. **Microcode:** `microasm` (a port of the microassembler) writes microcode bands, plus the boot ROM, which loads `/SYS/UCODE/<band>` and then `/SYS/KERNEL`. This brings in the boot path that ADR 0011 reserved.
7. **`db`, the on-machine debugger.** A breakpoint replaces an opcode with a reserved trapping word, which the kernel's trap handler routes to the debugger task. This needs a small kernel addition.

### Session boot

- `/SYS/BOOT.CFG` names the session program, for example `SESSION=/BIN/SHELL`.
- `KernelMain` runs it, and falls back to `/BIN/SHELL` when the session is missing or keeps failing, under the existing backoff rules.
- In this phase the session is SHELL. The HolyC32 REPL replaces it in the next phase.

### The self-hosting proof

- The host build puts the compiler's sources and a `MAKEFILE` on the system disk under `/SRC/CC`.
- An MCP-driven test boots the kernel and runs `make` in `/SRC/CC`.
- It checks that the compiler CONS-32 builds is byte-for-byte identical to the one the host builds per file from the same sources.
- It then uses the new compiler on CONS-32 to compile a program, and runs it.

This test runs for a long time, so it is `make test-selfhost`, outside `make test`.

## Consequences

- CONS-32 builds its own software without the Mac. The Mac stays the cross-development host.
- FAT v2 is a format break. Images are rebuilt or upgraded.
- The utilities are ordinary programs in `/BIN`, which any session can call.

## Alternatives

| Alternative | Why not |
| --- | --- |
| Rename the compiler sources to 8.3 | It damages the host tree for a disk limitation, and every later program would hit the same wall |
| VFAT-style long name chains | More code and more corruption cases than a wider entry |
| Content hashes for `make` | Slower, and the hashes need storing. The owner chose the counter |
| Keep whole-program compilation on CONS-32 | It needs about 78 MB on the host, which can never fit in 16 MiB |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
