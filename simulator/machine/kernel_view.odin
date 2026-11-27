package machine

import "core:strings"

// The records a CONS-32 kernel keeps for debuggers (spec/abi/kernel-v1.md, ADR 0011 "Debugging
// through MCP"): the info block at 003FFF00, the crash record, the task table and the symbol
// table. They are read through read_memory, so only RAM is touched, and nothing is read but these
// records. Every address and count the info block gives is checked before it is used.

KERNEL_INFO_ADDRESS :: 0x003FFF00
KERNEL_MAGIC :: 0x4B323343 // the bytes "C32K"
KERNEL_VERSION :: 1
KERNEL_TASKS :: 64
CRASH_BACKTRACE :: 13
SHIM_BLOCK :: 0x00400000
CODE_AREA_END :: 0x00800000

@(private = "file")
INFO_WORDS :: 10
@(private = "file")
CRASH_WORDS :: 32
@(private = "file")
TASK_WORDS :: 16
@(private = "file")
SYMBOL_WORDS :: 8
@(private = "file")
TASK_STATES :: 5
@(private = "file")
TASK_PRIORITIES :: 3
@(private = "file")
POOL_PAGES :: 1024
@(private = "file")
SYMBOL_CAPACITY :: 1024

Kernel_Error :: enum {
	None,
	No_Kernel, // the info block's magic is not "C32K"
	Bad_Version, // a kernel interface other than v1
	Bad_Layout, // a misaligned record, one past RAM, or a task or symbol capacity out of range
	Truncated_Symbols, // a symbol count above the capacity, or a table that leaves RAM
	Corrupt_Record, // a current task id, task entry, symbol shim or crash record field out of range
}

Kernel_Info :: struct {
	version, crash_record, task_table, task_capacity: u32,
	symbol_table, symbol_count, symbol_capacity:      u32,
	current_task, ticks:                              u32,
}

// The crash record, its trap frame words named as in Trap_Frame. A sequence of 0 means no crash.
Crash_Record :: struct {
	sequence, task:                       u32,
	name:                                 string,
	reason, pc, npc, dsp, rsp, fp:        u32,
	ds_limit, ds_base, rs_limit, rs_base: u32,
	ie, fault_address:                    u32,
	backtrace:                            []u32,
}

Task_Entry :: struct {
	id, state, priority: u32,
	name:                string,
	heap_pages, entry:   u32,
	exit_code:           i32,
	parent:              u32,
}

Kernel_Symbol :: struct {
	name:         string,
	shim, target: u32,
}

// Everything read_kernel_view decodes: all 64 task entries, free ones included, and the symbol
// entries in use. Strings and slices are allocated with context.allocator; destroy_kernel_view
// frees them.
Kernel_View :: struct {
	info:    Kernel_Info,
	crash:   Crash_Record,
	tasks:   []Task_Entry,
	symbols: []Kernel_Symbol,
}

// Decodes the info block and the three records. On an error it returns an empty view.
read_kernel_view :: proc(machine: ^Machine) -> (Kernel_View, Kernel_Error) {
	view: Kernel_View
	error: Kernel_Error
	view.info, error = read_kernel_info(machine)
	if error == .None {
		view.crash, error = read_crash_record(machine, view.info)
	}
	if error == .None {
		view.tasks, error = read_tasks(machine, view.info)
	}
	if error == .None {
		view.symbols, error = read_symbols(machine, view.info)
	}
	if error != .None {
		destroy_kernel_view(&view)
	}
	return view, error
}

destroy_kernel_view :: proc(view: ^Kernel_View) {
	delete(view.crash.name)
	delete(view.crash.backtrace)
	for task in view.tasks {
		delete(task.name)
	}
	delete(view.tasks)
	for symbol in view.symbols {
		delete(symbol.name)
	}
	delete(view.symbols)
	view^ = {}
}

// The entries of live tasks, in id order, sharing the view's strings.
live_tasks :: proc(view: Kernel_View) -> []Task_Entry {
	live := make([dynamic]Task_Entry, 0, len(view.tasks))
	for task in view.tasks {
		if task.state != 0 {
			append(&live, task)
		}
	}
	return live[:]
}

read_kernel_info :: proc(machine: ^Machine) -> (info: Kernel_Info, error: Kernel_Error) {
	words := read_words(machine, KERNEL_INFO_ADDRESS, INFO_WORDS) or_return
	defer delete(words)
	if words[0] != KERNEL_MAGIC {
		return {}, .No_Kernel
	}
	if words[1] != KERNEL_VERSION {
		return {}, .Bad_Version
	}
	info = {words[1], words[2], words[3], words[4], words[5], words[6], words[7], words[8], words[9]}
	if info.task_capacity != KERNEL_TASKS || info.symbol_capacity > SYMBOL_CAPACITY ||
	   !fits(machine, info.crash_record, CRASH_WORDS) ||
	   !fits(machine, info.task_table, KERNEL_TASKS * TASK_WORDS) {
		return {}, .Bad_Layout
	}
	if info.symbol_count > info.symbol_capacity ||
	   !fits(machine, info.symbol_table, int(info.symbol_count) * SYMBOL_WORDS) {
		return {}, .Truncated_Symbols
	}
	if info.current_task >= KERNEL_TASKS {
		return {}, .Corrupt_Record
	}
	return info, .None
}

@(private = "file")
read_crash_record :: proc(machine: ^Machine, info: Kernel_Info) -> (record: Crash_Record, error: Kernel_Error) {
	words := read_words(machine, info.crash_record, CRASH_WORDS) or_return
	defer delete(words)
	count := int(words[18])
	if count > CRASH_BACKTRACE || words[1] >= KERNEL_TASKS {
		return {}, .Corrupt_Record
	}
	frame := words[6:18]
	record = {
		words[0], words[1], decode_name(words[2:6]),
		frame[0], frame[1], frame[2], frame[3], frame[4], frame[5],
		frame[6], frame[7], frame[8], frame[9], frame[10], frame[11],
		make([]u32, count),
	}
	copy(record.backtrace, words[19:19 + count])
	return record, .None
}

@(private = "file")
read_tasks :: proc(machine: ^Machine, info: Kernel_Info) -> ([]Task_Entry, Kernel_Error) {
	words, error := read_words(machine, info.task_table, KERNEL_TASKS * TASK_WORDS)
	if error != .None {
		return nil, error
	}
	defer delete(words)
	tasks := make([]Task_Entry, KERNEL_TASKS)
	for &task, id in tasks {
		entry := words[id * TASK_WORDS:][:TASK_WORDS]
		task = {entry[0], entry[1], entry[2], decode_name(entry[3:7]), entry[7], entry[8], i32(entry[9]), entry[10]}
	}
	for task, id in tasks {
		if task.id != u32(id) || task.state >= TASK_STATES || task.priority >= TASK_PRIORITIES ||
		   task.heap_pages > POOL_PAGES || task.entry >= machine.ram_bytes {
			corrupt := Kernel_View{tasks = tasks}
			destroy_kernel_view(&corrupt)
			return nil, .Corrupt_Record
		}
	}
	return tasks, .None
}

@(private = "file")
read_symbols :: proc(machine: ^Machine, info: Kernel_Info) -> ([]Kernel_Symbol, Kernel_Error) {
	count := int(info.symbol_count)
	words, error := read_words(machine, info.symbol_table, count * SYMBOL_WORDS)
	if error != .None {
		return nil, error
	}
	defer delete(words)
	symbols := make([]Kernel_Symbol, count)
	for &symbol, index in symbols {
		entry := words[index * SYMBOL_WORDS:][:SYMBOL_WORDS]
		symbol = {decode_name(entry[0:6]), entry[6], entry[7]}
	}
	for symbol, index in symbols {
		if symbol.shim != SHIM_BLOCK + 8 * u32(index) {
			corrupt := Kernel_View{symbols = symbols}
			destroy_kernel_view(&corrupt)
			return nil, .Corrupt_Record
		}
	}
	return symbols, .None
}

// Whether words 32-bit words from address are aligned and lie in RAM.
@(private = "file")
fits :: proc(machine: ^Machine, address: u32, words: int) -> bool {
	return address % 4 == 0 && u64(address) + 4 * u64(words) <= u64(machine.ram_bytes)
}

// Reads count words through read_memory, at most MAX_ACCESS_COUNT at a time. The caller checked
// the range with fits, so a failure is a layout error. The result belongs to the caller.
@(private = "file")
read_words :: proc(machine: ^Machine, address: u32, count: int) -> ([]u32, Kernel_Error) {
	words := make([]u32, count)
	for start := 0; start < count; start += MAX_ACCESS_COUNT {
		chunk := min(count - start, MAX_ACCESS_COUNT)
		values, error := read_memory(machine, address + 4 * u32(start), chunk, 4)
		if error != .None {
			delete(words)
			return nil, .Bad_Layout
		}
		copy(words[start:], values)
		delete(values)
	}
	return words, .None
}

// A NUL-padded name field as text: the bytes before the first NUL. A byte outside printable ASCII,
// a quote or a backslash shows as '?', so a name never needs escaping in a reply.
@(private = "file")
decode_name :: proc(words: []u32) -> string {
	builder := strings.builder_make()
	for word in words {
		for lane in u32(0)..<4 {
			character := byte(word >> (8 * lane))
			if character == 0 {
				return strings.to_string(builder)
			}
			printable := character >= ' ' && character <= '~' && character != '"' && character != '\\'
			strings.write_byte(&builder, character if printable else '?')
		}
	}
	return strings.to_string(builder)
}
