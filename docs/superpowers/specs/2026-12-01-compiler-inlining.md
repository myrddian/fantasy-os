<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Direct-call inlining in cons32cc

C and HolyC32 accept three function specifiers. `inline` gives automatic selection a
preference. `__noinline` vetoes both inliners. An evaluated direct call to an
`__always_inline` function must expand or produce a diagnostic at its call site.
Declarations and definitions share the policy. An ordinary out-of-line definition
remains available to function pointers.

Expansion binds arguments once, in their normal order, with the usual conversions
and record calling convention. Each copy gets fresh automatic storage, labels and
a common return point. Ordinary code generation emits all memory accesses with
their original qualifiers. Recursive cycles, interrupt or variadic callees and
bodies that access machine context or contain inline assembly cannot expand.
The planner also checks each reachable call for a context observer, an indirect callback or
a callee defined outside the compilation. Such a callee could call back or inspect the frame.
Interrupt handlers and callers that directly inspect or change machine context also retain
their calls. The new inliner requires a compatible prototype and leaves loop-stack
instrumentation intact. A forced request diagnoses these exclusions. Expansion is bounded
to 32 nested copies, 1,024 copies per emitted function and the target image's frame limit.

`--auto-inline` opts into automatic selection. A scan of the visible definitions
measures their raw instruction counts, counts direct sites and computes the SSA
block weight at each call. Smaller functions, single-site functions and sites in
hot loops receive priority within a per-caller code-growth budget. Additional
automatic expansion inside a copy is disabled to bound growth. The budget is 12
raw instructions plus one eighth of the caller's original instruction count. The
cost includes forced descendants. A cold ordinary callee may use up to 10 raw
instructions, with 10 extra each for a hint and a single direct use, and 12 more
at a site whose block weight exceeds one. Automatic copies use at most 64 frame
bytes per body. Forced calls also work with automatic selection off. The existing `--inline-static-leaves` mode
remains available. Measure automatic selection independently on each compiler
path before considering a default change.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
