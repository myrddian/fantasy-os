# CONS-32 coding standard

Use UTF-8, LF, a final newline and no trailing whitespace. Keep one logical operation per line. Aim for 100 columns and wrap at logical boundaries. Longer lines are reasonable for URLs, test fixtures and exact protocol strings. Use blank lines to separate stages of a routine. Format new code and the blocks you change. Keep broad formatting-only edits separate from functional changes.

## C17 hardware model

- Use four spaces per indentation level. Put a function's opening brace on the next line and attach control-flow braces to the statement. Brace every control-flow body. Put case labels at the same indentation as their switch and indent case bodies.
- Use `snake_case` for functions, variables, fields and enum tags, `PascalCase` for internal typedefs and `UPPER_SNAKE_CASE` for constants and enumerators. Prefix public symbols with `cons32_` or `CONS32_`. Declare file-local functions and tables `static`. List the matching header before other includes.
- Use `uint32_t` for datapath words and deliberate modulo-2^32 arithmetic, and size other state to the signals it represents. Validate ranges before indexing, shifting or narrowing. State intended wraparound in the specification. Use unsigned operations for bit fields and explicit masks and shifts for packed encodings. [CERT integer rules](https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules/integers-int/) · [Intentional unsigned wraparound](https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/rules/integers-int/int30-c/)
- Keep machine state in caller-owned storage. Use bounded loops, fixed-size arrays, explicit reset behavior and deterministic clock transitions. Keep I/O, heap allocation, wall-clock time and mutable globals outside the hardware model. Validate all effects of an edge before committing architectural writes that a fault must suppress.
- Keep the ABI versioned and use fixed-width scalars and explicitly sized buffers across it. Keep C structs opaque and encode persistent data field by field. Update the ABI and timing specifications when the observable contract changes.

Use the repository's `.clang-format` with clang-format 20 or newer. Apply it to selected C files with `clang-format -i path/to/file.c`. The configuration uses LLVM as a baseline with four-space indentation and function braces on a new line. [Clang format options](https://clang.llvm.org/docs/ClangFormatStyleOptions.html)

## Odin host code

- Use tab indentation with a four-column display width. Attach opening braces, align case labels with their switch and include trailing commas in multiline literals. Use braces for branches and loops. Prefer a multiline block to `do` or a one-line conditional.
- Use `snake_case` for procedures, values and packages, `Ada_Case` for types and enum values and `UPPER_SNAKE_CASE` for constants. Preserve exact names at external boundaries, including C symbols, encoded mnemonics and protocol keys.
- Keep C declarations in bindings. Keep machine control independent of the command-line monitor and MCP. Return actionable errors for input failures, document who owns allocations and release allocations using the same allocator. Validate image contents before replacing a running machine's state.
- Build with warnings as errors. Use `-strict-style -vet-tabs -disallow-do` for new packages and apply `-vet` where its diagnostics fit the package. Formatting rules apply to changed blocks in older files without requiring a repository-wide conversion. [Odin examples naming and style](https://github.com/odin-lang/examples/wiki/Naming-and-style-convention)

## Build scripts, specifications and tests

- Use tabs for Make recipe lines, and POSIX `sh` with four-space indentation for shell scripts. Quote file paths and handle failed commands explicitly.
- Use comments to explain hardware timing, encoding, ownership or another decision that the code alone cannot show. Describe clock edges and fault behavior in the specification when they change.
- Run `make test` from the project root. Use independent expected words, phases and values for hardware tests. Exercise normal entry points and check boundaries and the absence of unintended state changes on rejection.

Editor defaults for these file types live in `.editorconfig`. [EditorConfig specification](https://spec.editorconfig.org/)
