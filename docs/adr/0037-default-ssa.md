<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# ADR 0037 — Use SSA by default in cons32cc

**Status** Accepted, 2026-12-01.

## Decision

Host and guest C and HolyC32 builds use SSA by default for native images and ELF objects.
Use `--no-ssa` for one translation or `make CONS32CC_SSA=0` to select the frame-based
backend throughout a system build, including the installed guest compiler. An explicit
`--ssa` selects SSA in either build. The SSA backend may choose frame-based code for
individual functions under its existing eligibility and cost rules. Automatic inlining
is an independent option enabled with `--auto-inline`. [Backend design](0036-ssa-optimiser.md)

## Evidence

Across boot, DUEL parsing, the Lisp REPL and guest CC, SSA used 111,513,233 clocks against
113,442,234 for the frame-based backend, a 1.70% reduction. The complete console script
spilled 29,763 words on SSA and 40,021 on the frame-based backend. The first 60 million
console clocks spilled 187 and 185 respectively. Forcing a pending timer during the
debug-frame REPL free took 7,516 clocks with SSA and 7,517 with the frame-based backend.
Separate loader intervals exceed the 8,295-clock budget on both backends.
[Matched workload and timing results](../research/ssa-optimisation-tactics.md#verified-allocator-follow-up)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
