<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0035 · Native Lisp stack reserve and pair membership

**Status** Proposed and implemented for evaluation on the cycle-counted simulator.

A compiled Lisp continuation checks both native stack reserves before entering guest code.
Checking four context registers at each entry cost 159 clocks including a call, frame, return
and halt in the isolated baseline. Runtime list traversal checks the tag, arena extent and
allocation bit for each cons. Most reads in the editor come from traversing runtime argument
lists, even when the application source contains few calls to CAR or CDR.

Allocate ordinary no-operand v6 dispatch entries for STACKROOM and LIVEPAIR. Install both
once with the stock control store. The latter takes the world's bitmap and an offset and works
on unpinned worlds. It deliberately leaves field selection to the caller. A caller that needs
both fields can read both after one liveness check. The Lisp allocator still owns storage
reservation, publication and the collector's barriers. The host bootstrap uses the equivalent
bitmap test. No CPU datapath or snapshot format change is required.

The language compiler uses rooted argument slots and live function cells for builtin calls.
This saves argument-list allocation and logical apply frames while retaining Lisp redefinition.
User code can redefine a named function even while evaluating an operand of an already compiled
call. Hardware CAR and CDR are available to the compiler through a validated read subroutine.
EQ and signed relational tests share a checked continuation bridge.

The prior same-address experiment measured 5.27 ms per paced editor key for the two-field
helper alone. General argument slots had a substantially larger effect across the editor and
game. A simple ABI for slot membership also helps single-field reads and list validation.
Broader wrapper inlining requires guards for every replaceable link. Measurements and the
remaining costs are recorded in the [integrated study](../research/lisp-runtime-integrated.md).
The [native ISA](../../spec/isa/native-v6.md#lisp-runtime-instructions) defines traps and operands.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
