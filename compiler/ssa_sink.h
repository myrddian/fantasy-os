/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_SSA_SINK_H
#define CONS32_COMPILER_SSA_SINK_H

#include "ssa.h"

/* ssa_sink.c: before step 4's liveness, moves each pure operation whose value is passed to a block
 * parameter q to just after the last operation of its block that reads q, so that q is dead where
 * the value is made and the two may share one home (ssa_color.c). An increment made before the
 * old value's last use, as the tree walker writes p++, then writes the old value's home directly
 * and the back edge needs no copy. The operation stays in its block and moves past no call, no
 * fresh or device access and no operation that uses it. Returns the operations moved. */
int ssa_sink(SsaFunc *f);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
