/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package blockbench

// The bus-idle rows (ABI v18 host counters): the share of edges that leave the main bus free,
// with the runs of consecutive free edges, for long block operations, a CPU-bound native loop
// and a Lisp computation typed into the REPL. Each is traced edge by edge.

import "core:fmt"
import "cons32:native"
import "cons32:simulator/machine"

LOOP_TURNS :: 20_000
REPL_FORM :: "(let ((a nil)) (dotimes (i 300 (length a)) (setq a (cons (* i i) a))))"
REPL_RESULT :: "300"
REPL_PROMPT :: "LISP>"
REPL_TRACE_CHUNK :: 1_000_000
REPL_TRACE_LIMIT :: 2_000_000_000

report_idle :: proc(system: ^machine.Machine) {
	fmt.println("\nbus idle (idle: no transaction presented or latched for the MIR; prefetch and empty split it)")
	trace_image(system, "MOVEW 4096 RAM", block_image(.MOVEW, 0x200000, 0x100000, LARGE))
	trace_image(system, "MOVEW 4096 page", block_image(.MOVEW, DRAW_PAGE, 0x100000, LARGE))
	trace_image(system, "MOVER 320x240 RAM", rect_image(.MOVER, RECT_RAM, RECT_SOURCE, 320, 240, SCREEN, 0))
	trace_image(system, "MOVER 320x240 page", rect_image(.MOVER, DRAW_PAGE, RECT_SOURCE, 320, 240, SCREEN, 0))
	trace_image(system, "native ALU loop", loop_image(LOOP_TURNS))
}

// Runs a fixture from load to HALT edge by edge and prints its trace. It releases image.
trace_image :: proc(system: ^machine.Machine, label: string, image: []byte) {
	defer delete(image)
	if !machine.load_native(system, image) {
		fmt.printfln("%s did not load", label)
		return
	}
	trace: machine.Idle_Trace
	machine.trace_bus_idle(system, &trace, EDGE_LIMIT)
	machine.close_idle_trace(&trace)
	if machine.inspect(system).phase != .Halted {
		fmt.printfln("%s did not halt", label)
		return
	}
	machine.print_idle_trace(label, trace)
}

// Integer arithmetic on the on-chip data stack, never deeper than three entries:
// n; loop: DUP JZ done; DUP DUP MUL OVER ADD LIT XOR LIT SHL DROP; LIT 1 SUB; JMP loop; done: HALT.
loop_image :: proc(turns: u32) -> []byte {
	builder: Builder
	lit(&builder, turns)
	loop := 2 * u32(len(builder.slots))
	op(&builder, .DUP)
	exit := len(builder.slots) + 1
	with(&builder, .JZ, 0)
	for opcode in ([?]native.Opcode{.DUP, .DUP, .MUL, .OVER, .ADD}) {
		op(&builder, opcode)
	}
	lit(&builder, 0x5a5a5a5a)
	op(&builder, .XOR)
	lit(&builder, 3)
	op(&builder, .SHL)
	op(&builder, .DROP)
	lit(&builder, 1)
	op(&builder, .SUB)
	with(&builder, .JMP, loop)
	done := 2 * u32(len(builder.slots))
	builder.slots[exit], builder.slots[exit + 1] = u16(done), u16(done >> 16)
	op(&builder, .HALT)
	return finish(&builder)
}

// Boots the REPL disk, types REPL_FORM at the prompt and traces from Return to the result.
report_repl_idle :: proc(kernel_path, disk_path: string) {
	system: machine.Machine
	if !boot_disk(&system, kernel_path, disk_path) {
		return
	}
	defer machine.destroy(&system)
	if !wait_screen(&system, REPL_PROMPT) || !type_form(&system, REPL_FORM) {
		fmt.eprintln("The Lisp REPL did not take the bench form")
		return
	}
	trace: machine.Idle_Trace
	machine.push_key(&system, machine.SCANCODE_RETURN, true)
	machine.push_key(&system, machine.SCANCODE_RETURN, false)
	for edges := 0; edges < REPL_TRACE_LIMIT; edges += REPL_TRACE_CHUNK {
		if !machine.trace_bus_idle(&system, &trace, REPL_TRACE_CHUNK) {
			break
		}
		if lisp_screen_has(&system, REPL_RESULT) {
			machine.close_idle_trace(&trace)
			machine.print_idle_trace("Lisp REPL path", trace)
			return
		}
	}
	fmt.eprintln("The Lisp REPL did not print the bench result")
}

wait_screen :: proc(system: ^machine.Machine, line: string) -> bool {
	for blanks := 0; blanks < LISP_BLANK_LIMIT; blanks += LISP_STEP_BLANKS {
		if lisp_screen_has(system, line) {
			return true
		}
		result, ran := machine.run_vblanks(system, LISP_STEP_BLANKS)
		if !ran || result.state.phase == .Halted || result.state.fault != .None {
			return false
		}
	}
	return false
}

// Types text as fast as the input FIFO drains, a frame at a time.
type_form :: proc(system: ^machine.Machine, text: string) -> bool {
	rest := text
	for frames := 0; len(rest) > 0 && frames < LISP_BLANK_LIMIT; frames += 1 {
		take := min(len(rest), machine.input_free(system))
		if take > 0 {
			if _, ok := machine.type_text(system, rest[:take]); !ok {
				return false
			}
			rest = rest[take:]
		}
		if _, ran := machine.run_vblanks(system, 1); !ran {
			return false
		}
	}
	return len(rest) == 0
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
