<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# ELF relocatable objects v1

`cons32cc FILE` writes one ELF32 relocatable object for its input file, and `cons32cc --compile-all -c FILE...` for several input files together ([ADR 0011](../../docs/adr/0011-phase5c-kernel.md#relocatable-objects)). The code inside is the code of the [C calling convention v1](c-calling-v1.md) for [native ISA v2](../isa/native-v2.md), for [native ISA v4](../isa/native-v4.md) with `--isa=4`, or for [v5](../isa/native-v5.md) with `--isa=5`, and only its placement changes: every address the code or data holds is a relocation, so the object runs at whatever address a loader puts it. This spec defines the subset of ELF that the objects use. A loader may rely on everything here and on nothing else. Multi-byte fields are little-endian, as in the [ELF specification](https://refspecs.linuxfoundation.org/elf/gabi4+/contents.html).

## Header

| Field | Value |
| --- | --- |
| `e_ident` | `7F 45 4C 46`, `EI_CLASS` 1 (ELFCLASS32), `EI_DATA` 1 (ELFDATA2LSB), `EI_VERSION` 1, `EI_OSABI` 0, the rest 0 |
| `e_type` | 1 (ET_REL) |
| `e_machine` | `0xC032` |
| `e_version` | 1 |
| `e_entry`, `e_phoff`, `e_flags` | 0 |
| `e_shoff` | the offset of the section header table |
| `e_ehsize`, `e_phentsize`, `e_phnum` | 52, 0, 0 |
| `e_shentsize`, `e_shnum`, `e_shstrndx` | 40, 9, 6 |

**`e_machine` is unofficial.** No `e_machine` value is assigned to CONS-32, so `0xC032` was chosen: it reads as the machine's name, and it lies far from the low values that the registry assigns. Host tools such as `readelf` accept the objects and show the machine as unknown. If an official value is ever assigned, a new version of this spec moves to it.

## Sections

An object has exactly these nine sections, in this order:

| Index | Name | `sh_type` | `sh_flags` | `sh_link` | `sh_info` | `sh_addralign` | `sh_entsize` | Contents |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | | SHT_NULL | 0 | 0 | 0 | 0 | 0 | the null section |
| 1 | `.text` | SHT_PROGBITS | ALLOC, EXECINSTR | 0 | 0 | 4 | 0 | every instruction, in the order of the compiler's list |
| 2 | `.data` | SHT_PROGBITS | WRITE, ALLOC | 0 | 0 | 4 | 0 | every initialized data word, in list order |
| 3 | `.bss` | SHT_NOBITS | WRITE, ALLOC | 0 | 0 | 4 | 0 | the static objects without an initializer, each aligned to 4 |
| 4 | `.symtab` | SHT_SYMTAB | 0 | 5 | first global | 4 | 16 | the symbols |
| 5 | `.strtab` | SHT_STRTAB | 0 | 0 | 0 | 1 | 0 | the symbol names |
| 6 | `.shstrtab` | SHT_STRTAB | 0 | 0 | 0 | 1 | 0 | the section names |
| 7 | `.rel.text` | SHT_REL | INFO_LINK | 4 | 1 | 4 | 8 | the relocations of `.text` |
| 8 | `.rel.data` | SHT_REL | INFO_LINK | 4 | 2 | 4 | 8 | the relocations of `.data` |

Every section is present even when it is empty. `sh_addr` is 0 throughout.

**Placement.** The compiler builds one list of instructions, data words and labels, the same list that the C32N image and `-S` are written from. In an object, each instruction goes to `.text` and each data word to `.data`, both in list order, so a jump table goes to `.data` and the code that indexes it stays in `.text`. A label is at the offset of the next entry that occupies space, in that entry's section, or at the end of `.text` when nothing follows it. Instructions keep their encoding: an opcode word, then the operand word when the instruction has one.

**File layout.** The 52-byte header comes first. The contents of sections 1 to 8 follow in index order, each starting at a multiple of 4 and padded with zero bytes to the next one. `.bss` occupies no bytes in the file. The section header table comes last. A loader must use the offsets in the headers, not this order.

## Symbols

`.symtab` holds, in this order:

1. the null symbol;
2. one `STT_SECTION` symbol each for `.text`, `.data` and `.bss`, at indices 1, 2 and 3;
3. every local symbol with a name;
4. every global symbol, starting at the index in `sh_info` of `.symtab`.

**Which symbols.** Every symbol that has an assembly name ([symbols](c-calling-v1.md#symbols)) is in the table: each function and static object that the object defines, and each one that its code or data refers to. Unnamed labels, such as branch targets and jump tables, are not.

| Symbol | Binding | `st_shndx` | `st_value` |
| --- | --- | --- | --- |
| a static function or object, a block static, a literal, or a HolyC32 file's top-level routine (the names beginning with `__S` or `__D`) | `STB_LOCAL` | its section | its offset in the section |
| a compiler-internal helper (`__cc_copy4`, `__cc_copy1`, `__cc_zero4`) | `STB_LOCAL`, since every object has its own copy | 1 | its offset |
| a defined function or object with external linkage, and the `__cc_entry` of a program object | `STB_GLOBAL` | its section | its offset |
| a referenced external symbol that the inputs do not define, including the layout names `__kernel_start`, `__bss_start`, `__bss_end`, `__heap_start` and `__heap_end` | `STB_GLOBAL` | `SHN_UNDEF` | 0 |
| a HolyC32 device | `STB_LOCAL` | `SHN_ABS` | its address |

`st_type` is `STT_FUNC` in `.text`, `STT_OBJECT` in `.data` and `.bss`, and `STT_NOTYPE` otherwise. `st_size`, `st_other` and the values of undefined symbols are 0.

## Relocations

There is one relocation type:

| Name | Value | Field | Calculation |
| --- | --- | --- | --- |
| `R_CONS32_32` | 1 | the 32-bit word at `r_offset` | S + A, modulo 2^32 |

S is the final address of the symbol in `ELF32_R_SYM(r_info)`, and A, the addend, is the word in place: relocations are `SHT_REL`, never `SHT_RELA`. Native operands and data words are absolute addresses, so this one type covers every reference: `LIT`, `JMP`, `JZ`, `CALL` and the other operands, function pointers and addresses in static initializers.

- **Which words.** Every operand or data word that names a symbol in `.text`, `.data` or `.bss`, or an undefined one, has exactly one relocation. For an instruction, `r_offset` is the offset of its operand word, 4 past the opcode. For a data word it is the word's own offset. No other word has one.
- **Which symbol.** A relocation names the target symbol when it has a `.symtab` entry, with A the offset within the target, so `&array[3]` of `int array[]` names `array` with 12 in place. A relocation of an unnamed label names that label's section symbol instead, with A the label's offset in the section plus the offset within the target.
- **Absolute words.** A word that refers to a device has its address in place and no relocation.

## Program and library objects

An object is a **program object** when its inputs define `main` or contain a HolyC32 top-level statement, or, with `-nostart`, when they define `_start`. Any other object is a **library object**. The runtime compiled with `--compile-all -c` is one, and so is a file of helper functions.

- A program object defines the global function `__cc_entry` at offset 0 of `.text`.
- A library object has no `__cc_entry` and no code that runs by itself.
- A program is exactly one program object plus any number of library objects. A loader rejects a set with no program object or with more than one.
- `__cc_entry` and `main` belong to their program. A loader never exports either into a symbol table that other programs share, such as the kernel's system symbol table. A program's other globals may be exported.

## Entry

The entry `__cc_entry` takes no arguments and returns an `int`. It first calls `__cc_libc_init`, the start-up of the [C library](#the-c-library), with `CALL __cc_libc_init`, so every program object has the undefined global symbol `__cc_libc_init`, resolved like any other. If the inputs declare `__cc_libc_init` themselves, the call names that same symbol. It then calls each HolyC32 file's top-level routine in the order the files were given, then, if the inputs define `main`, calls it and returns its result. A void `main`, or a program object of top-level statements without `main`, gives 0 ([startup](c-calling-v1.md#startup)).

- **`main(argc, argv)`.** When `main` takes two parameters, `__cc_entry` gets them from the kernel export `char **TaskArgv(int32_t *argc)` ([programs](kernel-v1.md#programs)), so such a program object has the undefined global symbol `TaskArgv`, resolved like any other. After `CALL __cc_libc_init` and the top-level routines, the code is `ENTER 4; LEAL -4; CALL TaskArgv; LDL -4; SWAP; CALL main`, then `LIT 0` for a void `main`, then `LEAVE; RET`. If the inputs declare `TaskArgv` themselves, the call names that same symbol. Only the number of parameters decides: their types are not checked, and a `main` whose two parameters are not `int` and `char **` gets the two words anyway.
- **Any other `main`.** It is called with `LIT 0` pushed per parameter, so `main(void)` is called as before.

- **`-nostart`.** The object that defines `_start` is the program object, and its `__cc_entry` is `CALL _start; HALT`, with no call of `__cc_libc_init`, the code at address 0 of an image ([startup](c-calling-v1.md#startup)), whether or not the inputs define `main` or top-level statements. An object without `_start` is a library object. This is how the [kernel object](#the-kernel-object) is built.

A C32N image, which `compiler/runtime/start.c` starts, never imports `TaskArgv`: its `__cc_main` calls `main` with argc 0 and a NULL argv.

The loader does what `compiler/runtime/start.c` does before `__cc_main`: it clears BSS, gives the allocator its heap and initializes the console, or supplies the runtime functions that make these unnecessary. An object has no code at address 0, no `_start`, and no `__cc_toplevel`, `__cc_main` or `__cc_halt`.

## Heap requests

A program may ask the loader for a heap size by defining the global object `__cc_heap_pages`, for example `unsigned int __cc_heap_pages = 768;` in any of its objects. It is an ordinary `STB_GLOBAL` `STT_OBJECT` symbol in `.data`, whose initial word is the request in 4 KiB pool pages. The kernel's loader reads it and gives the task the larger of the request and the caller's heap size ([programs](kernel-v1.md#programs)). Under [kernel interface v2](kernel-v2.md#task-heaps) the heap grows as the program allocates, so the request is a start size, not a limit: a program asks for more only to start with it. ld keeps the symbol global in a merged object ([merged objects](#merged-objects)). The loader exports only functions, so the name never reaches the system symbol table. A program that does not define it gets the caller's heap size, as before.

## Compiling objects

`cons32cc file [-o out]` compiles the file as a program and writes an object, adding no runtime source files. `-c` is accepted and changes nothing. `cons32cc --compile-all -c file... [-o out]` does the same for several files as one program, which is how the runtime is built. The runtime functions a program calls (`memset`, `malloc`, `Print`, `abort` and the others) are therefore undefined symbols for the loader to resolve. The default output is the input's stem plus `.o` in the working directory, or `a.o` with `--compile-all -c`. With `--compile-all`, `-c` with `-S` or `-E` is an error (per file, `-c` is ignored, and `-S` and `-E` write their usual output). `--isa=3` is refused for objects. `--isa=4` permits the v3 instruction set in the v4 layout, including `SETTVEC`. `--isa=5` permits the v5 pair instructions and context builtins. The builder selects suitable ELF objects for the native version that the boot image loads, because the ELF header carries no native version. A per-file `-o` that ends in `.c32n` gets a warning, since the output is an object. The undefined-reference check still applies to symbols with internal linkage, and an object must still fit the code region below `00C00000`.

## Merged objects

`ld` (`tools/ld/`) merges ELF v1 objects into one program object with the header, the nine sections and the file layout above ([ADR 0015](../../docs/adr/0015-system-utilities.md#the-compiler-and-the-build-tools)). It is written in the compiler's C subset behind `compiler/sys.h`, so the same source builds on the host, as `build/cons32-ld`, and on CONS-32.

```text
ld [--libc FILE | --nostdlib | --library] [--export NAME]... -o OUT OBJ...
```

The inputs are program and library objects, which ld checks as `elflink` does: the header values, the nine sections by name and type, and that every table, name and relocated word lies inside the file. ld also requires the rules of [symbols](#symbols) and [relocations](#relocations): locals before the `sh_info` of `.symtab` and globals from it on, a `.strtab` that ends with NUL, every defined symbol inside its section, an undefined symbol only as a global with a name, an absolute one only as a local, and every relocation an `R_CONS32_32` on a whole word of its section that names a symbol other than an absolute one. Exactly one input must be a program object, or none with `--library`.

- **The C library.** ld links the [C library](#the-c-library) into a program by default, as one more input after the others. On CONS-32 it is `/SYS/LIB/LIBC.O`. On the host it is the file that `--libc FILE` names, and a link with neither `--libc` nor `--nostdlib` fails with `ld: no C library; pass --libc FILE or --nostdlib`. `--nostdlib` links no library, so the names that it would define stay undefined, as kernel imports. The kernel object and bare-metal images link with `--nostdlib`. The kernel exports none of the library's names ([exports](kernel-v2.md#exports)), so a program linked with `--nostdlib` must define every one it uses, `__cc_libc_init` among them, or it does not load. ld checks the library as any other input, and a library that defines `__cc_entry` is a second program object. `--libc` twice, or with `--nostdlib` or `--library`, is a usage error.
- **Library objects.** `--library` merges library objects into one library object and links no C library. An input that defines `__cc_entry` is an error, `ld: --library: a program object defines __cc_entry:` followed by the objects that do. The output's globals are the `--export` names, under the same rules as for a program, and `__cc_heap_pages` when an input defines it. This is how the C library is built.
- **Layout.** The program object comes first, so its `__cc_entry` stays at offset 0 of `.text`, and the other objects follow in argument order, then the C library. A `--library` link keeps argument order. The `.text` of each object starts at the next multiple of 4 in the merged `.text`, after a short `NOP` (bytes `43 00`) when the text before it ends at an odd half-word, so a loop head the compiler word-aligned within its object stays aligned; the same holds for `.data` and `.bss`. A merged section whose size does not fit in 32 bits is an error, so every offset in the output fits too.
- **Globals.** Every defined global is resolved across the objects. A global defined in two objects is an error that names the symbol and both objects, except that a global of the C library that another object also defines is that object's: the library's copy stays a local of the library, which its own relocations still name, so a program that defines its own copy of a library name keeps it. An undefined symbol that some object defines is resolved to that definition. One that no object defines stays undefined: it is a kernel import, resolved when the program loads.
- **Relocations.** Each relocation moves with its word. One whose symbol has a definition in the inputs becomes section-relative: it names the section symbol of the definition's section (1, 2 or 3), and the definition's offset in the merged section is added to the addend in place. A relocation against an import names the import, with its addend unchanged. The output therefore stays relocatable, and ld can link it again.
- **Symbols.** The output `.symtab` holds the null symbol and the three section symbols, then each object's named symbols in layout order and in the object's own order, each with its offset in the merged section. Every one is local except `__cc_entry`, which stays global as the program's entry, `__cc_heap_pages`, the heap request that the loader reads ([programs](kernel-v1.md#programs)), and the names given with `--export`. `__cc_entry` and `__cc_heap_pages` stay global whenever an object defines them. `__cc_heap_pages` must be a plain constant, an initial word with no relocation, because the loader reads it before it applies relocations. Then come those globals, then each import once, in order of first reference, as `STB_GLOBAL` with `SHN_UNDEF`. Local symbols keep their object's scope: two objects may each have a local of the same name, and each stays separate. Absolute symbols keep their value.
- **Exports.** A linked program therefore exports nothing by default, so that tools whose sources share names do not collide in the kernel's system symbol table and no name meets the 23-byte export limit ([programs](kernel-v1.md#programs)). `--export NAME` keeps the global NAME global. NAME must be a global function (`STT_FUNC`) that an object defines, with a name of at most 23 bytes, since the loader exports only functions and refuses a longer name. `__cc_entry` and `main` belong to the program and cannot be exported, so `--export` of either is an error, and so is `--export` of a data symbol or of a longer name. The loader never exports `__cc_entry` in any case, and exports only functions, so the data word `__cc_heap_pages` is never exported either. `--export __cc_heap_pages` is accepted and changes nothing.
- **Determinism.** The output depends only on the bytes of the inputs and of the C library, their order, the `--export` names and `--library`. No path, time or address goes into it, the library's path included.
- **Failure.** With no program object or more than one, ld fails with a message that lists the objects concerned. Any error, including an unreadable, truncated or malformed input or C library, a missing C library, a duplicate global, a usage error or a bad `--export` name, writes no output and exits with status 1.
- **Known limit.** ld does not remove an existing OUT when a link fails: the file stays as it was. If writing OUT itself fails, a partial file may remain. Removing it needs a `sys_remove` entry in `compiler/sys.h`, which a later version adds.

## The C library

The C library is one library object, `build/libc.o` on the host and `/SYS/LIB/LIBC.O` on the system disk, with the same bytes, which ld links into each program ([ADR 0016](../../docs/adr/0016-memory-layout.md#amendment-the-c-library-is-linked-into-each-program-2026-11-27)). The build compiles `compiler/runtime/string.c`, `buddy.c`, `buddy_blocks.c`, `buddy_resize.c` and `libc_start.c` each on its own with `cons32cc -I kernel/include` and merges them in that order with `ld --library`, exporting the library's names, so every other symbol of it is local.

- **Its names.** The string functions `memcpy`, `memmove`, `memset`, `memcmp`, `memchr`, `strlen`, `strcmp`, `strncmp`, `strchr`, `strrchr`, `strcpy`, `strncpy` and `strcat`, every function that `string.h` declares, the heap's `malloc`, `free`, `realloc` and `calloc`, and `abs`, `exit`, `abort` and `__cc_libc_init`.
- **Not in it.** The console functions, `Print`, `cons32_print`, `cons32_vprint`, `cons32_putc`, `cons32_puts` and `cons32_set_attr`, stay kernel exports, because the console and its lock belong to the kernel.
- **Its imports.** The kernel calls `TaskId`, `TaskMem`, `PagesTake`, `PagesGive`, `ProgramLock`, `ProgramUnlock` and `TaskExit`, and `cons32_puts`.
- **Start-up.** `__cc_libc_init`, which every program object's [entry](#entry) calls before anything else, reads the calling task's first heap run with `TaskMem(TaskId(), …)` and makes it the first arena of a buddy heap, the runtime's `cons32_buddy_` calls, with `PagesTake` and `PagesGive` as the calls that take and give back further runs. The arenas, blocks, growth and large requests are those of [task heaps](kernel-v2.md#task-heaps). A task for which `TaskMem` fails or reports no first run starts with no arena, and its first request takes a run.
- **Heap.** `malloc`, `free`, `calloc` and `realloc` are the `cons32_buddy_` calls on that heap, each holding `ProgramLock` and `ProgramUnlock` around its heap work, so that the program's threads can share it ([program lock](kernel-v2.md#program-lock)). The lock covers all of a call's heap work, its `PagesTake` and `PagesGive` calls included. `calloc` clears its block and `realloc` copies the old contents outside it, through the heap's `lock` and `unlock` fields, so neither holds interrupts off for time in proportion to the size. Its code and state lie in the program's own memory, so a program that damages its heap harms only itself. Its page calls are charged to the program whose code makes them, so an export that allocates uses its own program's heap and runs whichever task calls it ([exports](kernel-v2.md#task-heaps)). An export called before its program's start-up has run finds no heap, and its `malloc` returns NULL.
- **Exit.** `exit(n)` is `TaskExit(n)`. `abort()` prints `abort` and a newline with `cons32_puts`, then calls `TaskExit(-1)`. Misuse of the heap, a `free` of a pointer that is not a live block or a second `free`, calls `abort`.
- **Programs without it.** The kernel exports neither `__cc_libc_init` nor any other library name ([exports](kernel-v2.md#exports)). A program linked with `--nostdlib` that calls `malloc` without defining it is refused at load with `TaskRun: unresolved symbol malloc`, and one that does not define `__cc_libc_init` is refused with `TaskRun: NAME is not linked with the C library; link it with LD`, NAME being the task name, whichever of its imports nobody exports. It never runs half-linked.
- **Its own start-up.** A program that defines `__cc_libc_init` itself, as ld lets it ([merged objects](#merged-objects)), replaces the library's start-up, so the library's heap is never set up: `malloc`, `calloc` and `realloc` return NULL, `free` does nothing, and no message says why. Such a program must bring its own heap or use none.
- **Arguments.** The kernel places a program's arguments in a run of their own, apart from the first heap run ([programs](kernel-v2.md#programs)), so the library takes that run whole and `argv` stays intact.

The v5.1 profile can instead link the same libc ABI from `build/libc-v5.1.o` with
`ld --libc build/libc-v5.1.o ...`. Use this artifact with the v5.1 kernel. This ELF revision
has no target-profile field. The buddy allocator, initialization hooks, imports and export names
are identical to the default library.

The profiled `memcpy`, `memmove` and `memset` return their usual destination. Small transfers,
non-RAM ranges and the task's data-stack area use the existing scalar implementations.
Ordinary ranges use byte moves for unequal alignment and word transfers with scalar heads and
tails otherwise. A right-overlapping move processes the high end first. The linker retains each
program's independent C library and its existing kernel page ownership.

`make bench-libc-profile` measures completed calls with the same v5.1 clock on both paths.
For aligned 256- and 512-byte cases, the extra 64 words cost 6,720 → 1,874 edges for `memcpy`,
22,016 → 1,694 for right-overlapping `memmove`, and 5,184 → 1,508 for `memset`. The fixture
also reports short and unaligned-tail sizes. The profiled functions select the block path at
52 bytes for ordinary copy, 16 for right overlap and 44 for fill.

## The kernel object

The kernel is one program object ([ADR 0016](../../docs/adr/0016-memory-layout.md#the-kernel)). Its sources and the runtime's, except `start.c`, are each compiled with `cons32cc --isa=4 -nostart`, so the kernel's `boot.c`, which defines `_start`, is the program object, and `ld --nostdlib` merges them all. The merged object's only imports are some of the five **layout names**, which the boot stage defines. Any other import is an error.

The **boot stage**, `boot/stage.c`, is a C32N v5 image, compiled with `--compile-all --isa=5` together with `kernel/elf.c`, `kernel/reloc.c` and the object's bytes as a C array (`scripts/words2c.sh`). The host loads it at 0. Let `T` be the RAM size. It runs these steps in order:

1. Read `RAM_SIZE` ([peripherals v6](../devices/mmio-v6.md)) and initialize the console.
   Show progress before validation and relocation. The kernel continues at the resulting cursor.
2. Parse the object as the kernel's loader does, and check that every undefined symbol is a layout name.
3. Place the kernel below the [stack slots](../isa/native-v4.md#memory-layout), copy `.text` and `.data`, clear `.bss`, give every symbol its address and apply the relocations, by the same source as the program loader, `kernel/reloc.c`.
4. Call `__cc_entry` at `__kernel_start` on the default stacks from the v4 memory layout. The kernel never returns.

| Name | Value |
| --- | --- |
| `__kernel_start` | `T − 200000h − round_up(S + 1 MiB, 4096)`, where `S` is `.text`, `.data` and `.bss` together, rounded up to 8. `.text` starts here |
| `__bss_start` | `__kernel_start` plus `.text` and `.data` |
| `__bss_end` | `__bss_start` plus `.bss` |
| `__heap_start` | `__bss_end` rounded up to 8: the system heap |
| `__heap_end` | `__heap_start + 1 MiB`, at or below `T − 200000h` |

**Failure.** When the object is not a program object or is corrupt, imports any other name, or does not fit between the boot stage's heap start and the stack slots, the boot stage prints `boot: ` and the reason on the text console and halts with TOS `424F4F54` ("BOOT"). An import other than a layout name prints `boot: undefined symbol NAME`.

## elflink

`elflink` (`tests/compiler/elflink/`) is a host test linker that proves objects relocate correctly before a CONS-32 loader exists. It is test tooling, not a product.

```text
elflink -o out.c32n -base ADDR obj...
```

`ADDR` is hexadecimal, a multiple of 4 and past the stub. `elflink` places all input `.text` sections in command-line order from `ADDR`. Each begins on a word boundary, with a short NOP (bytes `43 00`) filling any halfword gap between inputs. It then places all `.data` sections and finally all `.bss` sections, so BSS lies past the image end, and the heap starts at the BSS end rounded up to 8. It resolves undefined symbols against the globals of all the objects, applies every `R_CONS32_32`, and writes a [C32N v2 image](../isa/native-v2.md#native-image) that holds a stub at address 0, zeros up to `ADDR` and then the sections.

Exactly one of the objects must be a program object, in any position on the command line. The stub does what `start.c` does before `main`, calls that object's `__cc_entry` and halts with its result as TOS:

```text
LIT __bss_start; LIT 0; LIT __bss_end - __bss_start; CALL memset; DROP
LIT __heap_start; LIT 00C00000; CALL cons32_heap_init
CALL cons32_console_init
CALL __cc_entry; HALT
```

It also defines the symbols that `start.c` supplies to the runtime: `abort` (halt with TOS `DEADBEEF`), `exit` (halt with the status as TOS) and `abs`, `TaskArgv` (`LIT 0; SWAP; STORE; LIT none; RET; none: 0`), which stores argc 0 and returns an argv whose one entry is NULL, so `argv[argc]` is NULL, and `__cc_libc_init` (`RET`), which every program object's entry calls, together with the layout names `__bss_start`, `__bss_end` and `__heap_start`. With no program object or with more than one, `elflink` fails with a message that lists the objects concerned. A global defined twice is an error. So is an undefined symbol that no object defines, and the message names it. `elflink` links one program, so `main` and `__cc_entry` are never shared beyond it.

`elflink` checks each object against this spec: the header values, the nine sections by name and type, and that every table, name and relocated word lies inside the file. `make test-compiler` links every program in `tests/compiler/programs/` with the runtime object at `00100000` and requires the halt TOS, or trap, and the screen of its C32N build. A test program that defines no `main` and has no top-level statements compiles to a library object, and `elflink` must refuse it with the runtime.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
