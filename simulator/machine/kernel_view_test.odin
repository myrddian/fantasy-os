package machine

import "core:testing"

// Kernel records of the debugger (kernel_view.odin, kernel_symbols.odin), decoded from records
// built by hand in RAM as spec/abi/kernel-v1.md lays them out.

@(private = "file")
CRASH :: 0x00010000
@(private = "file")
TASKS :: 0x00011000
@(private = "file")
SYMBOLS :: 0x00012000

@(private = "file")
put :: proc(t: ^testing.T, system: ^Machine, address: u32, words: ..u32, loc := #caller_location) {
	testing.expect_value(t, write_memory(system, address, words, 4), Debug_Error.None, loc = loc)
}

@(private = "file")
put_name :: proc(t: ^testing.T, system: ^Machine, address: u32, name: string, loc := #caller_location) {
	bytes := make([]u32, len(name))
	defer delete(bytes)
	for index in 0..<len(name) {
		bytes[index] = u32(name[index])
	}
	testing.expect_value(t, write_memory(system, address, bytes, 1), Debug_Error.None, loc = loc)
}

@(private = "file")
put_info :: proc(t: ^testing.T, system: ^Machine, symbol_count: u32) {
	put(t, system, KERNEL_INFO_ADDRESS, KERNEL_MAGIC, 1, CRASH, TASKS, 64, SYMBOLS, symbol_count, 1024, 2, 77)
}

@(private = "file")
put_task :: proc(t: ^testing.T, system: ^Machine, id, state, priority: u32, name: string, pages, entry: u32) {
	address := TASKS + 64 * id
	put(t, system, address, id, state, priority)
	put_name(t, system, address + 12, name)
	put(t, system, address + 28, pages, entry, 0, 1)
}

@(private = "file")
put_symbol :: proc(t: ^testing.T, system: ^Machine, index: u32, name: string, target: u32) {
	address := SYMBOLS + 32 * index
	put_name(t, system, address, name)
	put(t, system, address + 24, SHIM_BLOCK + 8 * index, target)
}

// A booted kernel: four symbols, one of them withdrawn and one exported by a program, three live
// tasks, and two ended tasks that ran in the same code-area block. BADPTR crashed there.
@(private = "file")
put_kernel :: proc(t: ^testing.T, system: ^Machine) {
	put_info(t, system, 4)
	put_symbol(t, system, 0, "Print", 0x2000)
	put_symbol(t, system, 1, "malloc", 0x3000)
	put_symbol(t, system, 2, "Hook", 0x00401000)
	put_symbol(t, system, 3, "Gone", 0)
	for id in u32(0)..<64 {
		put(t, system, TASKS + 64 * id, id)
		put(t, system, TASKS + 64 * id + 36, 0xFFFFFFFF)
	}
	put_task(t, system, 0, 2, 2, "idle", 0, 0x1800)
	put_task(t, system, 1, 3, 0, "kernel", 0, 0x1900)
	put_task(t, system, 2, 1, 1, "SHELL", 16, 0x00400800)
	put_task(t, system, 3, 0, 1, "BADPTR", 0, 0x00402000)
	put_task(t, system, 4, 0, 1, "HELLO", 0, 0x00402000)
	put(t, system, CRASH, 1, 3)
	put_name(t, system, CRASH + 8, "BADPTR")
	put(t, system, CRASH + 24, 12, 0x00402010, 0x00402014, 0x00E0FFF8, 0x00F0FFF0, 0x00F0FFE8,
		0x00E0C000, 0x00E10000, 0x00F0C000, 0x00F10000, 1, 0x01000000, 2, 0x00402008, 0x2010)
}

@(test)
kernel_records_decode :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_kernel(t, &system)

	view, error := read_kernel_view(&system)
	defer destroy_kernel_view(&view)
	if !testing.expect_value(t, error, Kernel_Error.None) {
		return
	}
	testing.expect_value(t, view.info, Kernel_Info{1, CRASH, TASKS, 64, SYMBOLS, 4, 1024, 2, 77})
	if testing.expect_value(t, len(view.symbols), 4) {
		testing.expect_value(t, view.symbols[1], Kernel_Symbol{"malloc", 0x00400008, 0x3000})
		testing.expect_value(t, view.symbols[3], Kernel_Symbol{"Gone", 0x00400018, 0})
	}
	live := live_tasks(view)
	defer delete(live)
	if testing.expect_value(t, len(live), 3) {
		testing.expect_value(t, live[0], Task_Entry{0, 2, 2, "idle", 0, 0x1800, 0, 1})
		testing.expect_value(t, live[2], Task_Entry{2, 1, 1, "SHELL", 16, 0x00400800, 0, 1})
	}
	testing.expect_value(t, view.tasks[5].exit_code, -1)

	crash := view.crash
	testing.expect(t, crash.sequence == 1 && crash.task == 3 && crash.name == "BADPTR")
	testing.expect(t, crash.reason == 12 && crash.pc == 0x00402010 && crash.fault_address == 0x01000000)
	testing.expect(t, crash.ie == 1 && crash.fp == 0x00F0FFE8 && crash.rs_base == 0x00F10000)
	testing.expect(t, len(crash.backtrace) == 2 && crash.backtrace[0] == 0x00402008 && crash.backtrace[1] == 0x2010)

	// A name is cut at its NUL, and a byte that would need escaping in a reply shows as '?'.
	put_name(t, &system, SYMBOLS + 32 * 3, "G\"o\x01\\\x00ne")
	odd, odd_error := read_kernel_view(&system)
	defer destroy_kernel_view(&odd)
	testing.expect(t, odd_error == .None && odd.symbols[3].name == "G?o??")
}

@(test)
kernel_addresses_resolve :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	put_kernel(t, &system)
	view, error := read_kernel_view(&system)
	defer destroy_kernel_view(&view)
	if !testing.expect_value(t, error, Kernel_Error.None) {
		return
	}

	Case :: struct {
		address: u32,
		place:   Symbol_Place,
	}
	cases := [?]Case{
		// A shim belongs to its entry, withdrawn or not, and the offset is from the shim.
		{0x00400004, {"Print", 4, .Shim, 0x00400000, 0x2000, 0}},
		{0x0040001C, {"Gone", 4, .Shim, 0x00400018, 0, 0}},
		// The kernel image: the exported function with the highest target at or below.
		{0x2010, {"Print", 0x10, .Function, 0x00400000, 0x2000, 0}},
		{0x3000, {"malloc", 0, .Function, 0x00400008, 0x3000, 0}},
		// The code area: a program's export, a live task's program and the crashed task's,
		// which wins over an ended task whose block it reused.
		{0x00401004, {"Hook", 4, .Function, 0x00400010, 0x00401000, 0}},
		{0x00400900, {"SHELL", 0x100, .Program, 0, 0x00400800, 2}},
		{0x00402008, {"BADPTR", 8, .Program, 0, 0x00402000, 3}},
	}
	for item in cases {
		place, found := resolve_address(view, item.address)
		testing.expectf(t, found && place == item.place, "%08x: %v %v", item.address, found, place)
	}
	// Below the first export, past the kernel image (the lowest record), between the used shims
	// and the first program, and outside the code area, nothing fits.
	for address in ([?]u32{0x100, CRASH, 0x00400020, 0x00800000, 0x01000000}) {
		_, found := resolve_address(view, address)
		testing.expectf(t, !found, "%08x resolved", address)
	}

	symbol, found := find_symbol(view, "malloc")
	testing.expect(t, found && symbol == Kernel_Symbol{"malloc", 0x00400008, 0x3000})
	gone, gone_found := find_symbol(view, "Gone")
	testing.expect(t, gone_found && gone.target == 0)
	_, missing := find_symbol(view, "Nope")
	testing.expect(t, !missing)
}

@(test)
kernel_view_rejects_bad_records :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	_, error := read_kernel_view(&system)
	testing.expect_value(t, error, Kernel_Error.No_Kernel)

	put_kernel(t, &system)
	Case :: struct {
		address, word: u32,
		error:         Kernel_Error,
	}
	cases := [?]Case{
		{KERNEL_INFO_ADDRESS, 0x4B323344, .No_Kernel},
		{KERNEL_INFO_ADDRESS + 4, 2, .Bad_Version},
		{KERNEL_INFO_ADDRESS + 8, CRASH + 2, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 8, 0x00FFFFC0, .Bad_Layout},
		{KERNEL_INFO_ADDRESS + 16, 63, .Bad_Layout},
		// A symbol table cut off by the end of RAM, and a count above the capacity.
		{KERNEL_INFO_ADDRESS + 20, 0x00FFFFC0, .Truncated_Symbols},
		{KERNEL_INFO_ADDRESS + 24, 1025, .Truncated_Symbols},
		{TASKS + 64 * 9, 8, .Corrupt_Record},
		{TASKS + 64 * 2 + 4, 5, .Corrupt_Record},
		{TASKS + 64 * 2 + 8, 3, .Corrupt_Record},
		{TASKS + 64 * 2 + 28, 1025, .Corrupt_Record},
		{TASKS + 64 * 2 + 32, 0x01000000, .Corrupt_Record},
		{KERNEL_INFO_ADDRESS + 32, 64, .Corrupt_Record},
		{CRASH + 72, 14, .Corrupt_Record},
	}
	for item in cases {
		before, _ := read_memory(&system, item.address, 1, 4)
		defer delete(before)
		put(t, &system, item.address, item.word)
		view, view_error := read_kernel_view(&system)
		testing.expectf(t, view_error == item.error, "%08x = %08x: %v", item.address, item.word, view_error)
		destroy_kernel_view(&view)
		put(t, &system, item.address, before[0])
	}
	view, restored := read_kernel_view(&system)
	destroy_kernel_view(&view)
	testing.expect_value(t, restored, Kernel_Error.None)
}

// A trap in the handler while the frame is still busy is a double fault: the CPU halts and
// STATUS stays 1, so the report shows a delivery in progress with the first trap's frame.
@(test)
crash_report_shows_delivery_in_progress :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	quiet := read_crash_report(&system)
	testing.expect(t, !quiet.in_delivery && quiet.kernel == .No_Kernel)

	b: Builder
	b.version = 3
	install(&b)
	mark(&b, "trap")
	op(&b, .DROP) // empty stack: reason 1
	mark(&b, "handler")
	op(&b, .DROP) // the trap stack is empty too
	pc := b.labels["trap"]
	state := run_native(t, &system, finish(&b), 20_000_000)
	testing.expect(t, state.phase == .Halted || state.phase == .Faulted)

	report := read_crash_report(&system)
	defer destroy_kernel_view(&report.view)
	testing.expect(t, report.in_delivery)
	testing.expect(t, report.frame.status == 1 && report.frame.reason == 1 && report.frame.pc == pc)
	testing.expect_value(t, report.state.phase, state.phase)
	testing.expect_value(t, report.kernel, Kernel_Error.No_Kernel)
}
