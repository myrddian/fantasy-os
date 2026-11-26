package debugui

import "core:fmt"
import "core:strconv"
import "core:strings"
import "cons32:simulator/debugview"

// The command line's commands (docs/adr/0014-host-debugger.md, Global Constraints):
//
//	run | pause | step [n] | over | go ADDR | break ADDR | clear ADDR | mem ADDR | dis ADDR
//
// ADDR is a hex number, with or without a 0x prefix, or a kernel symbol name. A name is tried first
// unless it carries the 0x prefix, which always means hex, so a symbol that looks like a number
// stays reachable and any number stays writable.

MAX_STEP_COUNT :: 100_000 // one command never blocks the frame for longer than this many steps

// A request for a pane to show an address. A pane that honours it clears pending (Task 5).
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
	case "go", "break", "clear", "mem", "dis":
		return address_command(v, ui, fields[0], args)
	}
	return fmt.tprintf("unknown command %q", fields[0])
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
		return fmt.tprintf("running to %08X", address)
	case "break":
		if !debugview.set_breakpoint(v, address) {
			return fmt.tprintf("break: cannot set a breakpoint at %08X (misaligned or all 16 in use)", address)
		}
		return fmt.tprintf("breakpoint set at %08X", address)
	case "clear":
		if !debugview.clear_breakpoint(v, address) {
			return fmt.tprintf("clear: no breakpoint at %08X", address)
		}
		return fmt.tprintf("breakpoint cleared at %08X", address)
	case "mem":
		ui.show_memory = {true, address}
		return fmt.tprintf("memory at %08X", address)
	}
	ui.show_code = {true, address}
	return fmt.tprintf("disassembly at %08X", address)
}

// A hex number or a kernel symbol. The second result is an error message, "" when it parsed.
@(private = "file")
parse_address :: proc(v: ^debugview.Debug_View, text: string) -> (u32, string) {
	digits := text
	prefixed := strings.has_prefix(text, "0x") || strings.has_prefix(text, "0X")
	if prefixed {
		digits = text[2:]
	} else if address, found := debugview.lookup(v, text); found {
		return address, ""
	}
	value, ok := strconv.parse_u64_of_base(digits, 16)
	if ok && len(digits) <= 8 && !strings.contains_any(digits, "_+-") {
		return u32(value), ""
	}
	if prefixed || ok {
		return 0, fmt.tprintf("%q is not a 32-bit hex number", text)
	}
	if strings.contains_any(text[:1], "0123456789") {
		return 0, fmt.tprintf("%q is not a hex number", text)
	}
	return 0, fmt.tprintf("unknown symbol %q", text)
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
