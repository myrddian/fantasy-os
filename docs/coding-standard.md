<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 coding standard

Use UTF-8, LF, a final newline and no trailing whitespace. Keep one logical operation per line. Aim for 100 columns and wrap at logical boundaries. Longer lines are reasonable for URLs, test fixtures and exact protocol strings. Use blank lines to separate stages of a routine. Format new code and the blocks you change. Keep broad formatting-only edits separate from functional changes.

## Structure and size

Each file owns one responsibility and is named for it, for example `snapshot.c` or `options.odin`. Do not create catch-all files such as `utils`, `helpers`, `misc` or `common`. Put new behavior in the file that owns it, or start a new file when no existing one does.

| Limit | Warning | Error |
| --- | --- | --- |
| Lines per source file | 375 | 400 |
| Lines per C function or Odin procedure | 60 | 100 |
| Columns per line outside `tests/` and URLs | — | 120 |

`make check` enforces these limits, and `make test` runs it first. The limits cover C, headers, Odin, shell, microassembly and native assembly under the source directories. Specifications and documentation are exempt.

- Split a file at its responsibility boundaries before it reaches the error limit, not after. Move whole cohesive groups, such as a subsystem's state, transfer or validation. When a split needs private types, share them through an internal header or package-private declarations rather than widening the public ABI.
- Split a long routine into named steps that each do one thing. A large dispatch `switch` over a fixed encoding may approach the warning limit when every case is short.
- Do not pass the check by joining statements, packing literals or other tricks that hurt reading. Changing a limit or adding an exemption requires a change to this standard in its own commit.
- Search for existing code before adding a helper, and reuse it rather than duplicating logic. Keep each change scoped to its task, with no drive-by rewrites of unrelated code.
- Keep large data out of source. Tables, images and fixtures belong in their own files, loaded at build time as the native microcode image is.
- Commit sources only. Build output, generated images, binaries and vendored code stay out of the repository.

## C17 hardware model

- Use four spaces per indentation level. Put a function's opening brace on the next line and attach control-flow braces to the statement. Brace every control-flow body. Put case labels at the same indentation as their switch and indent case bodies.
- Use `snake_case` for functions, variables, fields and enum tags, `PascalCase` for internal typedefs and `UPPER_SNAKE_CASE` for constants and enumerators. Prefix public symbols with `cons32_` or `CONS32_`. Declare file-local functions and tables `static`. List the matching header before other includes.
- Use `uint32_t` for datapath words and deliberate modulo-2^32 arithmetic, and size other state to the signals it represents. Validate ranges before indexing, shifting or narrowing. State intended wraparound in the specification. Use unsigned operations for bit fields and explicit masks and shifts for packed encodings. [CERT integer rules](https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules/integers-int/) · [Intentional unsigned wraparound](https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules/integers-int/int30-c/)
- Keep machine state in caller-owned storage. Use bounded loops, fixed-size arrays, explicit reset behavior and deterministic clock transitions. Keep I/O, heap allocation, wall-clock time and mutable globals outside the hardware model. Validate all effects of an edge before committing architectural writes that a fault must suppress.
- `hardware/cpu` and `hardware/memory` are also built as one translation unit, `build/cpu-unit.c`, so the per-edge routines inline across files. File-local names and macro definitions there must not clash between files; the build fails if they do.
- Keep the ABI versioned and use fixed-width scalars and explicitly sized buffers across it. Keep C structs opaque and encode persistent data field by field. Update the ABI and timing specifications when the observable contract changes.

Use the repository's `.clang-format` with clang-format 20 or newer. Apply it to selected C files with `clang-format -i path/to/file.c`. The configuration uses LLVM as a baseline with four-space indentation and function braces on a new line. [Clang format options](https://clang.llvm.org/docs/ClangFormatStyleOptions.html)

## Odin host code

- Use tab indentation with a four-column display width. Attach opening braces, align case labels with their switch and include trailing commas in multiline literals. Use braces for branches and loops. Prefer a multiline block to `do` or a one-line conditional.
- Use `snake_case` for procedures, values and packages, `Ada_Case` for types and enum values and `UPPER_SNAKE_CASE` for constants. Preserve exact names at external boundaries, including C symbols, encoded mnemonics and protocol keys.
- Keep C declarations in bindings. Keep machine control independent of the command-line monitor and MCP. Return actionable errors for input failures, document who owns allocations and release allocations using the same allocator. Validate image contents before replacing a running machine's state.
- Build with warnings as errors. Use `-strict-style -vet-tabs -disallow-do` for new packages and apply `-vet` where its diagnostics fit the package. Formatting rules apply to changed blocks in older files without requiring a repository-wide conversion. [Odin examples naming and style](https://github.com/odin-lang/examples/wiki/Naming-and-style-convention)

## CONS-32 software in C and HolyC32

This category covers code that runs on CONS-32 itself ([ADR 0010](adr/0010-phase5a-platform-and-compiler.md)): the compiler in `compiler/`, its runtime in `compiler/runtime/` and, later, the kernel and other runtimes. The compiler is built for the host today and must keep compiling itself, so its source stays inside what `cons32cc` accepts.

- Write C99 with no floating point, no `long long`, no VLAs and no compiler extensions. Do not rely on a type size beyond the [C calling convention](../spec/abi/c-calling-v1.md): `char` is signed and 1 byte, `short` 2 bytes, and `int`, `long`, pointers and `size_t` 4 bytes. The host build uses `-std=c99 -Wall -Wextra -Werror -pedantic`.
- Include only the runtime's headers: `stdint.h`, `stddef.h`, `stdbool.h`, `stdarg.h`, `limits.h`, `string.h` and `stdlib.h`, and call only the functions they declare. The compiler itself uses `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strchr`, `malloc`, `free`, `realloc` and `abort`.
- Reach the host only through the portability layer `compiler/sys.h`: `sys_read_file`, `sys_write_file`, `sys_diag`, `sys_getenv`, `sys_exit`, and for `make` `sys_stamp` and `sys_run`. `compiler/sys_host.c` implements it with stdio and is the only file that may include `stdio.h`. `compiler/sys_stub.c` is the CONS-32 implementation used by the self-check, in which every entry point calls `abort`.
- `make compiler-selfcheck`, part of `make test`, compiles the compiler with itself in C mode and runs the image until its first host request. It also rejects compiler sources that call a runtime function outside the list above or include `stdio.h` or `cons32.h`. A change that steps outside the subset fails there.
- Write HolyC32 (`.HC`) by [HolyC32 language v1](../spec/lang/holyc32-v1.md). Follow the C17 layout and brace rules above in both dialects.
- The size limits in [structure and size](#structure-and-size) also apply to these files.

## Build scripts, specifications and tests

- Use tabs for Make recipe lines, and POSIX `sh` with four-space indentation for shell scripts. Quote file paths and handle failed commands explicitly.
- Use comments to explain hardware timing, encoding, ownership or another decision that the code alone cannot show. Describe clock edges and fault behavior in the specification when they change.
- Run `make test` from the project root. Use independent expected words, phases and values for hardware tests. Exercise normal entry points and check boundaries and the absence of unintended state changes on rejection.

Editor defaults for these file types live in `.editorconfig`. [EditorConfig specification](https://spec.editorconfig.org/)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
