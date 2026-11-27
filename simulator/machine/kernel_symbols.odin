package machine

// Addresses and names against a Kernel_View, and the state crash_report shows. The rules follow
// SymName (spec/abi/kernel-v1.md#symbol-calls) and extend it to loaded programs, which a debugger
// needs after a program has crashed and its exports were withdrawn.

Symbol_Kind :: enum {
	Shim, // an address in a used shim, offset from the shim
	Function, // an exported function, offset from its target
	Program, // a program's code, offset from its task's entry address
}

// Where an address belongs. A Program place names the task, has no shim and has the task's entry
// address as its target.
Symbol_Place :: struct {
	name:         string,
	offset:       u32,
	kind:         Symbol_Kind,
	shim, target: u32,
	task:         u32,
}

// Resolves an address as SymName does, and in the code area past the used shims also to the
// program of a task:
//
// - An address in a used shim belongs to that shim's entry, withdrawn or not.
// - An address in the kernel image belongs to the exported function with the highest target at
//   or below it, among those outside the code area. The image is taken to end at the lowest of
//   the three kernel records, which lie in its BSS, since the info block does not give
//   __bss_start. It starts wherever the boot stage placed it, so an address below every such
//   target belongs to nothing.
// - An address in the code area belongs to the highest of these at or below it: an exported
//   function there, the entry address of a live task, and that of the crashed program
//   (crashed_program). A tie goes to them in that order, since a live program shows what the
//   block holds now. The entry of a program's task is its __cc_entry, which starts its block.
//
// Anything else belongs to nothing. The name is the view's own storage.
resolve_address :: proc(view: Kernel_View, address: u32) -> (place: Symbol_Place, found: bool) {
	in_code: bool
	place, found, in_code = resolve_fixed(view, address)
	if !in_code {
		return place, found
	}
	place, found = live_code(view, address)
	if crashed, ok := crashed_program(view); ok {
		closer(&place, &found, address, crashed)
	}
	return place, found
}

// Resolves an address of the crash record, its PC or a return address, as it was when the task
// crashed. Shims and the kernel image do not change, so they resolve as resolve_address does. In
// the code area only the crashed program is named, and only when no other place lies between its
// entry and the address. A live program that starts at the crashed program's entry was loaded
// into the freed block afterwards, so the crashed program wins that tie. Anything else may have
// been loaded since the crash, so it resolves to nothing rather than to a guess.
resolve_crash_address :: proc(view: Kernel_View, address: u32) -> (Symbol_Place, bool) {
	place, found, in_code := resolve_fixed(view, address)
	if !in_code {
		return place, found
	}
	crashed, ok := crashed_program(view)
	if !ok || crashed.target > address {
		return {}, false
	}
	if live, live_found := live_code(view, address); live_found && live.target > crashed.target {
		return {}, false
	}
	crashed.offset = address - crashed.target
	return crashed, true
}

// Resolves a shim or a kernel-image address. in_code is true, with nothing found, for an address
// in the code area past the used shims.
@(private = "file")
resolve_fixed :: proc(view: Kernel_View, address: u32) -> (place: Symbol_Place, found, in_code: bool) {
	used_end := shims_end(view)
	if address >= SHIM_BLOCK && address < used_end {
		symbol := view.symbols[(address - SHIM_BLOCK) / 8]
		return {symbol.name, address - symbol.shim, .Shim, symbol.shim, symbol.target, 0}, true, false
	}
	if address >= used_end && address < CODE_AREA_END {
		return {}, false, true
	}
	image_end := kernel_image_end(view.info)
	if address >= image_end {
		return {}, false, false
	}
	for symbol in view.symbols {
		in_code_area := symbol.target >= SHIM_BLOCK && symbol.target < CODE_AREA_END
		if symbol.target != 0 && symbol.target < image_end && !in_code_area {
			closer(&place, &found, address, {symbol.name, 0, .Function, symbol.shim, symbol.target, 0})
		}
	}
	return place, found, false
}

// The highest exported function or live task entry in the code area at or below address.
@(private = "file")
live_code :: proc(view: Kernel_View, address: u32) -> (place: Symbol_Place, found: bool) {
	low := shims_end(view)
	for symbol in view.symbols {
		if symbol.target >= low && symbol.target < CODE_AREA_END {
			closer(&place, &found, address, {symbol.name, 0, .Function, symbol.shim, symbol.target, 0})
		}
	}
	for task in view.tasks {
		if task.state != 0 && task.entry >= low && task.entry < CODE_AREA_END {
			closer(&place, &found, address, {task.name, 0, .Program, 0, task.entry, task.id})
		}
	}
	return place, found
}

// The crashed program, placed at its entry address: the crash record's task entry while it is
// still free and has the record's name. Once the id is used again the entry is another task's,
// and nothing else records where the crashed program's block was, so there is none.
@(private = "file")
crashed_program :: proc(view: Kernel_View) -> (Symbol_Place, bool) {
	if view.crash.sequence == 0 {
		return {}, false
	}
	task := view.tasks[view.crash.task]
	if task.state != 0 || task.name != view.crash.name || task.entry < shims_end(view) ||
	   task.entry >= CODE_AREA_END {
		return {}, false
	}
	return {task.name, 0, .Program, 0, task.entry, task.id}, true
}

@(private = "file")
shims_end :: proc(view: Kernel_View) -> u32 {
	return SHIM_BLOCK + 8 * u32(len(view.symbols))
}

// Takes candidate when its target is at or below address and above the best so far.
@(private = "file")
closer :: proc(best: ^Symbol_Place, found: ^bool, address: u32, candidate: Symbol_Place) {
	if candidate.target > address || found^ && candidate.target <= best.target {
		return
	}
	best^ = candidate
	best.offset = address - candidate.target
	found^ = true
}

@(private = "file")
kernel_image_end :: proc(info: Kernel_Info) -> u32 {
	return min(info.crash_record, info.task_table, info.symbol_table)
}

// The symbol entry named name, withdrawn or not.
find_symbol :: proc(view: Kernel_View, name: string) -> (Kernel_Symbol, bool) {
	for symbol in view.symbols {
		if symbol.name == name {
			return symbol, true
		}
	}
	return {}, false
}

// The machine as crash_report shows it: the CPU state, the trap frame while a delivery is in
// progress and, when the info block is valid, the kernel's records. A delivery is in progress
// when the frame's STATUS is 1 (read_trap_frame). That is the case inside the kernel's handler,
// and after a halt during delivery: a double fault, or a bus error on the spill, which stops the
// machine before the handler frees the frame. view is valid when kernel is .None; free it with
// destroy_kernel_view.
Crash_Report :: struct {
	state:       State,
	in_delivery: bool,
	frame:       Trap_Frame,
	kernel:      Kernel_Error,
	view:        Kernel_View,
}

read_crash_report :: proc(machine: ^Machine) -> (report: Crash_Report) {
	report.state = inspect(machine)
	report.frame, report.in_delivery = read_trap_frame(machine)
	report.view, report.kernel = read_kernel_view(machine)
	return report
}
