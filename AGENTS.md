<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32

CONS-32 is the hardware and simulation project within fantasy-system. Start with [README.md](README.md).

## Read before changing anything

Read the `docs/` folder before you plan or edit, and read the parts of `spec/` that cover the area you touch.

- [docs/coding-standard.md](docs/coding-standard.md) is mandatory before writing code. It sets formatting, naming and the file and function size limits.
- [docs/adr/](docs/adr/) records why the architecture is shaped as it is. Do not reverse a decision without a new ADR.
- [docs/provenance/sources.md](docs/provenance/sources.md) governs outside code. Record its exact source and licensing terms before incorporating any.
- [docs/fpga-and-verification.md](docs/fpga-and-verification.md) and [docs/research/](docs/research/) give the hardware roadmap and background.
- `spec/` defines observable instruction, timing, ABI, image and snapshot semantics.

## Rules

- Write the hardware reference model in C17 using explicit fixed-width state and deterministic clock transitions.
- Write CONS-32 software in C or HolyC32 (ADR 0010). The compiler in `compiler/` is a strict C99 subset with no floating point, no `long long` and no VLAs, and it reaches the host only through `compiler/sys.h`.
- Keep machine control and host transports in Odin behind the versioned C ABI. Keep protocol details out of hardware code.
- Keep files and routines small and single-purpose. When a file or routine nears its limit, split it along its responsibilities instead of growing it. Never satisfy `make check` by cramming code.
- Update the specification and tests when observable instruction or timing semantics change.
- Run `make test` from the repository root before every commit, and `make test-desktop` when desktop code changed. `make test` runs `make check` first and only the suites under 60 seconds. Run `make test-all` once before a branch is offered for merge: it adds `make test-slow` and `make test-desktop`. Run `make test-selfhost` only when asked.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
