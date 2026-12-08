/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:strconv"
import "core:strings"
import "cons32:simulator/debugview"

// The command line's commands (docs/adr/0014-host-debugger.md, Global Constraints):
//
//	run | pause | step [n] | over | go ADDR | break ADDR | clear ADDR | mem ADDR | dis ADDR
//	help [2]
//
// ADDR is hex when the token is valid hex (an optional 0x prefix and 1 to 8 digits), so ADD and
// BEEF are numbers. Any other token is a kernel symbol name, and @name always looks a symbol up, so
// @ADD finds a function called ADD. The results echo the resolved address with its symbol.

// The pages of help, help and help 2. Each is at most HELP_COLUMNS wide, so it shows whole in an
// 80-column command row.
HELP_PAGES :: [?]string {
	"run pause step [n] over; go break clear mem dis ADDR; sym [ADDR|off]; help 2",
	"ADDR: hex if valid hex (ADD is a number), else a symbol; @name: a symbol",
}
HELP_COLUMNS :: 80

MAX_STEP_COUNT :: 100_000 // one command never blocks the frame for longer than this many steps

// A request for a pane to show an address. A pane that shows the address MUST clear pending
// when it does, or the request repeats every frame (Task 5).
Show_Request :: struct {
	pending: bool,
	address: u32,
}

// Runs one command line and returns a one-line result or error, allocated with
// context.temp_allocator. The caller shows it in the documentation line until the next input.
// An empty line returns "".
execute :: proc(v: ^debugview.Debug_View, ui: ^Ui, line: string) -> string {
	fields := strings.fields(line, context.temp_allocator)
	if len(fields) == 0 {
		return ""
	}
	args := fields[1:]
	switch fields[0] {
	case "run":
		return run_command(v, args)
	case "pause":
		debugview.pause(v)
		return fmt.tprintf("paused at %s", pc_text(v))
	case "step":
		return step_command(v, args)
	case "over":
		return over_command(v, args)
	case "help":
		return help_command(args)
	case "sym":
		return code_symbol_command(v, ui, args)
	case "go", "break", "clear", "mem", "dis":
		return address_command(v, ui, fields[0], args)
	}
	return fmt.tprintf("unknown command %q", fields[0])
}

// Shows why a run that advance drove stopped, as a command's result. The desktop calls it for each
// stop of a running machine except Budget and Paused; a pending target reached (None) says
// "reached".
report_stop :: proc(ui: ^Ui, v: ^debugview.Debug_View, stop: debugview.Stop) {
	set_result(ui, stop_text(v, stop, "reached"))
}

@(private = "file")
help_command :: proc(args: []string) -> string {
	pages := HELP_PAGES
	switch {
	case len(args) == 0:
		return pages[0]
	case len(args) == 1 && args[0] == "2":
		return pages[1]
	}
	return "usage: help [2]"
}

@(private = "file")
run_command :: proc(v: ^debugview.Debug_View, args: []string) -> string {
	if len(args) != 0 {
		return "usage: run"
	}
	debugview.resume(v)
	return "running"
}

@(private = "file")
over_command :: proc(v: ^debugview.Debug_View, args: []string) -> string {
	if len(args) != 0 {
		return "usage: over"
	}
	stop := debugview.step_over(v)
	if stop == .Running {
		return "stepping over"
	}
	return stop_text(v, stop, "stepped")
}

@(private = "file")
step_command :: proc(v: ^debugview.Debug_View, args: []string) -> string {
	count := 1
	if len(args) > 1 {
		return "usage: step [n]"
	}
	if len(args) == 1 {
		n, ok := strconv.parse_int(args[0], 10)
		if !ok {
			return fmt.tprintf("step: %q is not a decimal count", args[0])
		}
		if n < 1 || n > MAX_STEP_COUNT {
			return fmt.tprintf("step: the count must be 1 to %d", MAX_STEP_COUNT)
		}
		count = n
	}
	return stop_text(v, debugview.step(v, count), fmt.tprintf("stepped %d", count))
}

@(private = "file")
address_command :: proc(v: ^debugview.Debug_View, ui: ^Ui, name: string, args: []string) -> string {
	if len(args) != 1 {
		return fmt.tprintf("usage: %s ADDR", name)
	}
	address, error := parse_address(v, args[0])
	if error != "" {
		return error
	}
	switch name {
	case "go":
		if stop := debugview.run_to(v, address); stop != .Running {
			return stop_text(v, stop, "")
		}
		return fmt.tprintf("running to %s", addr_text(v, address))
	case "break":
		if !debugview.set_breakpoint(v, address) {
			return fmt.tprintf("break: cannot set a breakpoint at %08X (misaligned or all 16 in use)", address)
		}
		return fmt.tprintf("breakpoint set at %s", addr_text(v, address))
	case "clear":
		if !debugview.clear_breakpoint(v, address) {
			return fmt.tprintf("clear: no breakpoint at %s", addr_text(v, address))
		}
		return fmt.tprintf("breakpoint cleared at %s", addr_text(v, address))
	case "mem":
		ui.show_memory = {true, address}
		return fmt.tprintf("memory at %s", addr_text(v, address))
	}
	ui.show_code = {true, address}
	return fmt.tprintf("disassembly at %s", addr_text(v, address))
}

// A hex number or a kernel symbol. The second result is an error message, "" when it parsed.
@(private)
parse_address :: proc(v: ^debugview.Debug_View, text: string) -> (u32, string) {
	if strings.has_prefix(text, "@") {
		return symbol_address(v, text[1:])
	}
	digits := text
	prefixed := strings.has_prefix(text, "0x") || strings.has_prefix(text, "0X")
	if prefixed {
		digits = text[2:]
	}
	value, ok := strconv.parse_u64_of_base(digits, 16)
	if ok && !strings.contains_any(digits, "_+-") {
		if len(digits) > 8 {
			return 0, fmt.tprintf("%q is not a 32-bit hex number", text)
		}
		return u32(value), ""
	}
	if prefixed {
		return 0, fmt.tprintf("%q is not a 32-bit hex number", text)
	}
	return symbol_address(v, text)
}

@(private = "file")
symbol_address :: proc(v: ^debugview.Debug_View, name: string) -> (u32, string) {
	if address, found := debugview.lookup(v, name); found {
		return address, ""
	}
	return 0, fmt.tprintf("unknown symbol %q", name)
}

// The result line for a stop. done is what a stop of None says first, and "" means nothing ran.
@(private = "file")
stop_text :: proc(v: ^debugview.Debug_View, stop: debugview.Stop, done: string) -> string {
	where_ := pc_text(v)
	switch stop {
	case .None:
		return fmt.tprintf("%s, PC %s", done, where_)
	case .Breakpoint:
		return fmt.tprintf("breakpoint at %s", where_)
	case .Halted:
		return fmt.tprintf("halted at %s", where_)
	case .Faulted:
		return fmt.tprintf("faulted at %s", where_)
	case .Trapped:
		return fmt.tprintf("trap delivered, handler at %s", where_)
	case .Invalid:
		return "invalid: that address can never be dispatched (misaligned or outside RAM)"
	case .Paused:
		return "paused"
	case .Budget:
		return fmt.tprintf("no dispatch edge reached, PC %s", where_)
	case .Running:
		return "running"
	}
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
