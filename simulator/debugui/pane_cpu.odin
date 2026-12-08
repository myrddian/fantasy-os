/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import hw "cons32:simulator/bindings"
import "cons32:simulator/debugview"

// The CPU pane: every field ADR 0014 names, then the trap frame while a trap is delivered (A18
// holds a frame whose STATUS is 1). Outside native mode the native registers are shown but said
// to be unused.

pane_cpu :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	cpu := debugview.cpu(v)
	s := cpu.state
	n := s.native
	lines := make([dynamic]string, 0, 16, context.temp_allocator)
	append(&lines, fmt.tprintf("PHASE %v  FAULT %v  MODE %s", s.phase, s.fault, "native" if n.mode else "microcode"))
	append(&lines, fmt.tprintf("IR_ADDRESS %s", addr_text(v, n.ir_address)))
	append(&lines, fmt.tprintf("NPC        %08X", n.npc))
	append(&lines, fmt.tprintf("DSP %08X  DS_LIMIT %08X  DS_BASE %08X", n.dsp, n.ds_limit, n.ds_base))
	append(&lines, fmt.tprintf("RSP %08X  RS_LIMIT %08X  RS_BASE %08X", n.rsp, n.rs_limit, n.rs_base))
	append(&lines, fmt.tprintf("FP  %08X", cpu.fp))
	append(
		&lines,
		fmt.tprintf("IE %d  FAULT_VECTOR %d  FAULT_ADDRESS %08X", int(n.ie), int(n.fault_vector), n.fault_address),
	)
	if n.bus_profile == hw.BUS_PROFILE_V5_1 {
		append(
			&lines,
			fmt.tprintf(
				"REFUSALS %u  FIRST %08X  KIND %03X %s",
				n.fault_count, n.fault_first, n.fault_kind, hw.refusal_name(n.fault_kind),
			),
			fmt.tprintf(
				"STRICT %d  REPLY %03X %s  EXCEPTION %03X %s",
				n.fault_control, n.fault_reply, hw.refusal_name(n.fault_reply),
				n.fault_cause, hw.refusal_name(n.fault_cause),
			),
		)
	}
	if !n.mode {
		append(&lines, "not in native mode: the native registers are not in use")
	}
	if cpu.in_trap {
		f := cpu.frame
		append(&lines, fmt.tprintf("TRAP FRAME  STATUS %d  REASON %d", f.status, f.reason))
		append(&lines, fmt.tprintf("  PC %s  NPC %08X", addr_text(v, f.pc), f.npc))
		append(&lines, fmt.tprintf("  DSP %08X  RSP %08X  FP %08X", f.dsp, f.rsp, f.fp))
		append(&lines, fmt.tprintf("  DS_LIMIT %08X  DS_BASE %08X", f.ds_limit, f.ds_base))
		append(&lines, fmt.tprintf("  RS_LIMIT %08X  RS_BASE %08X", f.rs_limit, f.rs_base))
		append(&lines, fmt.tprintf("  IE %d  FAULT_ADDRESS %08X", f.ie, f.fault_address))
		if cause, present := f.refusal_cause.?; present {
			append(&lines, fmt.tprintf("  REFUSAL_CAUSE %03X  %s", cause, hw.refusal_name(cause)))
		}
	} else {
		append(&lines, "TRAP FRAME  none: no trap is being delivered")
	}
	for line, row in lines {
		pane_row(ui, body, row, line)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
